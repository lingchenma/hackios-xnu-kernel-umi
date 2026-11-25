/* Check the existing 20F66 Bluetooth system group after a real unlock. */
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <notify.h>
#include <os/log.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

@interface MCMSharedSystemDataContainer : NSObject
+ (instancetype)containerWithIdentifier:(NSString *)identifier createIfNecessary:(BOOL)create
                                existed:(BOOL *)existed error:(NSError **)error;
- (NSString *)identifier;
- (NSURL *)url;
@end

extern int MKBGetDeviceLockState(CFDictionaryRef options) __attribute__((weak_import));
enum { DeviceUnlocked = 0 };

/* The leaf URL comes from the service's own container lookup. Only record
 * fixed component labels and POSIX metadata, never paths or device records. */
static int inspect_directory(NSURL *directory, const char *label, int mode)
{
    const char *path = directory.fileSystemRepresentation;
    struct stat st;
    if (lstat(path, &st) != 0) {
        int error = errno;
        os_log(OS_LOG_DEFAULT, "UMI Bluetooth cache: %{public}s lstat=%{public}d", label, error);
        return error;
    }
    int error = ENOTDIR;
    if (S_ISDIR(st.st_mode))
        error = access(path, mode) == 0 ? 0 : errno;
    os_log(OS_LOG_DEFAULT, "UMI Bluetooth cache: %{public}s owner=%{public}u group=%{public}u mode=%{public}o access=%{public}d",
           label, (unsigned)st.st_uid, (unsigned)st.st_gid, (unsigned)(st.st_mode & 07777), error);
    return error;
}

static int inspect_cache(NSURL *root)
{
    NSURL *parent = root.URLByDeletingLastPathComponent;
    int parent_error = inspect_directory(parent, "SystemGroup", X_OK);
    if (parent_error == ENOTDIR) return parent_error;
    int error = inspect_directory(root, "container", X_OK);
    if (error) return error;
    NSURL *library = [root URLByAppendingPathComponent:@"Library" isDirectory:YES];
    error = inspect_directory(library, "Library", X_OK);
    if (error) return error;
    NSURL *database = [library URLByAppendingPathComponent:@"Database" isDirectory:YES];
    error = inspect_directory(database, "Database", W_OK | X_OK);
    /* The native daemon creates a missing database directory itself. */
    return error == ENOENT ? inspect_directory(library, "Library-create", W_OK | X_OK) : error;
}

static BOOL check_bluetooth_group(void)
{
    NSString *identifier = @"systemgroup.com.apple.bluetooth";
    NSError *error = nil;
    BOOL existed = NO;
    MCMSharedSystemDataContainer *group =
        [MCMSharedSystemDataContainer containerWithIdentifier:identifier createIfNecessary:NO
                                                      existed:&existed error:&error];
    NSURL *root = group.url;
    if (!existed || ![group.identifier isEqualToString:identifier] || !root.isFileURL) {
        os_log_error(OS_LOG_DEFAULT, "UMI Bluetooth: existing group lookup failed (%{public}ld)",
                     (long)error.code);
        return NO;
    }
    NSString *parent = root.URLByDeletingLastPathComponent.path;
    if ((![parent isEqualToString:@"/private/var/containers/Shared/SystemGroup"] &&
         ![parent isEqualToString:@"/var/containers/Shared/SystemGroup"]) ||
        ![[NSUUID alloc] initWithUUIDString:root.lastPathComponent]) {
        os_log_error(OS_LOG_DEFAULT, "UMI Bluetooth: unexpected group URL");
        return YES;
    }
    if (MKBGetDeviceLockState(NULL) != DeviceUnlocked) return NO;
    int error_number = inspect_cache(root);
    os_log(OS_LOG_DEFAULT, "UMI Bluetooth cache: uid=%{public}u gid=%{public}u result=%{public}d",
           (unsigned)geteuid(), (unsigned)getegid(), error_number);
    return YES;
}

void umi_bluetooth_check_cache_after_unlock(void)
{
    struct statfs volume;
    if (!MKBGetDeviceLockState || ![MCMSharedSystemDataContainer class] ||
        statfs("/private/var", &volume) != 0 || strcmp(volume.f_fstypename, "hfs") != 0) return;
    dispatch_queue_t queue = dispatch_queue_create("com.hakios.umi.bluetooth.cache", DISPATCH_QUEUE_SERIAL);
    __block int token = NOTIFY_TOKEN_INVALID;
    __block BOOL checked = NO, pending = NO;
    void (^check)(void) = ^{
        @autoreleasepool {
            if (checked || pending || MKBGetDeviceLockState(NULL) != DeviceUnlocked) return;
            pending = YES;
            /* The paired syslog stream attaches just after the first unlock. */
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC), queue, ^{
                @autoreleasepool {
                    pending = NO;
                    if (MKBGetDeviceLockState(NULL) != DeviceUnlocked) return;
                    checked = check_bluetooth_group();
                    if (checked && token != NOTIFY_TOKEN_INVALID) notify_cancel(token);
                }
            });
        }
    };
    /* Register and do the initial check on the same queue. This also covers
     * a daemon restart while the phone is already unlocked. */
    dispatch_async(queue, ^{
        uint32_t status = notify_register_dispatch("com.apple.springboard.lockstate", &token, queue,
                                                   ^(int unused) { (void)unused; check(); });
        if (status != NOTIFY_STATUS_OK) token = NOTIFY_TOKEN_INVALID;
        check();
    });
}

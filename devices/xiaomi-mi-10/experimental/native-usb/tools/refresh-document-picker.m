/* One-time cache migration for an existing iOS 20F66 data volume.
 * Run before launchd, after the missing stock extensions have been restored. */
#import <Foundation/Foundation.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static NSString *const containerRoot = @"/private/var/mobile/Containers/Data/InternalDaemon";
static const char backupName[] = ".umi-document-picker-20F66-v1";
static const char *const cacheNames[] = {
    "SystemDataOnly-com.apple.LaunchServices-4035-v2.csstore",
    "com.apple.LaunchServices-4035-v2.csstore",
};

static int openDirectory(int parent, const char *name)
{
    return openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

static BOOL isStockSystemReady(void)
{
    NSDictionary *version = [NSDictionary dictionaryWithContentsOfFile:@"/System/Library/CoreServices/SystemVersion.plist"];
    if (![version[@"ProductBuildVersion"] isEqual:@"20F66"]) return NO;
    NSDictionary *bundles = @{
        @"/System/Library/PrivateFrameworks/DocumentManagerUICore.framework/PlugIns/com.apple.DocumentManager.Service.appex":
            @"com.apple.DocumentManagerUICore.Service",
        @"/System/Library/Frameworks/FileProvider.framework/PlugIns/LocalStorageFileProvider.appex":
            @"com.apple.FileProvider.LocalStorage",
    };
    for (NSString *path in bundles) {
        NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[path stringByAppendingPathComponent:@"Info.plist"]];
        NSString *name = info[@"CFBundleExecutable"];
        if (![bundles[path] isEqual:info[@"CFBundleIdentifier"]] || ![name isKindOfClass:NSString.class] ||
            !name.length || ![name isEqual:name.lastPathComponent]) return NO;
        struct stat st;
        const char *exe = [path stringByAppendingPathComponent:name].fileSystemRepresentation;
        if (lstat(exe, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & 0111) || st.st_size <= 0) return NO;
    }
    return YES;
}

static BOOL isLaunchServicesContainer(int container)
{
    int fd = openat(container, ".com.apple.mobile_container_manager.metadata.plist",
                    O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return NO;
    struct stat st;
    unsigned char bytes[32768];
    ssize_t have = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (off_t)sizeof(bytes)) {
        while (have < st.st_size) {
            ssize_t n = read(fd, bytes + have, st.st_size - have);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            have += n;
        }
    }
    close(fd);
    if (!have || have != st.st_size) return NO;
    NSData *data = [NSData dataWithBytes:bytes length:(NSUInteger)have];
    id meta = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable
                                                        format:NULL error:NULL];
    return [meta isKindOfClass:NSDictionary.class] && [meta[@"MCMMetadataIdentifier"] isEqual:@"com.apple.lsd"];
}

/* Return 1 for the owner's regular file, 0 for absence, and -1 for an unsafe entry or an I/O error. */
static int cacheStatus(int dir, const char *name, uid_t uid)
{
    struct stat st;
    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) return errno == ENOENT ? 0 : -1;
    return S_ISREG(st.st_mode) && st.st_uid == uid ? 1 : -1;
}

static int refreshCaches(int container, int caches)
{
    uid_t uid = getuid();
    int saved = openDirectory(container, backupName);
    if (saved < 0 && errno != ENOENT) return -1;
    if (saved < 0) {
        /* A new data volume lets iOS build both caches without a migration. */
        for (unsigned i = 0; i < 2; ++i) {
            int exists = cacheStatus(caches, cacheNames[i], uid);
            if (exists != 1) return exists;
        }
        if (mkdirat(container, backupName, 0700) && errno != EEXIST) return -1;
        saved = openDirectory(container, backupName);
        if (saved < 0) return -1;
    }
    struct stat st;
    int result = -1;
    if (fstat(saved, &st) || st.st_uid != uid || (st.st_mode & 077) || flock(saved, LOCK_EX)) goto done;
    for (unsigned i = 0; i < 2; ++i) {
        const char *name = cacheNames[i];
        int backed = cacheStatus(saved, name, uid);
        if (backed < 0) goto done;
        /* An existing backup also marks this entry complete after a reboot.
         * Any replacement in Caches is owned by the new OS scan. */
        if (backed) continue;
        if (cacheStatus(caches, name, uid) != 1 || renameat(caches, name, saved, name)) goto done;
        if (fsync(saved) || fsync(caches)) goto done;
    }
    result = 0;
done:
    close(saved);
    return result;
}

int main(void)
{
    @autoreleasepool {
        if (!isStockSystemReady()) {
            fprintf(stderr, "UMI document picker: stock 20F66 extensions unavailable, skipping refresh\n");
            return 0;
        }
        NSError *error = nil;
        NSArray *entries = [NSFileManager.defaultManager contentsOfDirectoryAtPath:containerRoot error:&error];
        if (!entries) return error.code == NSFileReadNoSuchFileError ? 0 : 1;
        int root = openDirectory(AT_FDCWD, containerRoot.fileSystemRepresentation);
        if (root < 0) return 1;
        for (NSString *entry in entries) {
            int container = openDirectory(root, entry.fileSystemRepresentation);
            if (container < 0) continue;
            if (!isLaunchServicesContainer(container)) { close(container); continue; }
            close(root);
            if (setgid(501) || setuid(501)) { close(container); return 1; }
            int lib = openDirectory(container, "Library");
            int caches = lib >= 0 ? openDirectory(lib, "Caches") : -1;
            int savedErrno = errno;
            if (lib >= 0) close(lib);
            int rc = caches >= 0 ? refreshCaches(container, caches) : (savedErrno == ENOENT ? 0 : -1);
            if (caches >= 0) close(caches);
            close(container);
            fprintf(stderr, "UMI document picker: cache migration %s\n", rc == 0 ? "complete" : "failed");
            return rc == 0 ? 0 : 1;
        }
        close(root);
        return 0;
    }
}

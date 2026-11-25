/* macOS host test. The fake container manager operates only in a temporary directory. */
#import "../overlays/userland/src/umi_bluetooth_cache.m"
#include <assert.h>

static NSURL *temporaryRoot;
static int lockState;

int MKBGetDeviceLockState(CFDictionaryRef options)
{
    (void)options;
    return lockState;
}

@implementation MCMSharedSystemDataContainer
+ (instancetype)containerWithIdentifier:(NSString *)identifier createIfNecessary:(BOOL)create
                                existed:(BOOL *)existed error:(NSError **)error
{
    (void)error;
    assert([identifier isEqualToString:@"systemgroup.com.apple.bluetooth"] && !create);
    *existed = YES;
    return [self new];
}
- (NSString *)identifier { return @"systemgroup.com.apple.bluetooth"; }
- (NSURL *)url { return temporaryRoot; }
@end

int main(void)
{
    @autoreleasepool {
        NSFileManager *fm = NSFileManager.defaultManager;
        temporaryRoot = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
                         URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        assert([fm createDirectoryAtURL:temporaryRoot withIntermediateDirectories:NO attributes:nil error:nil]);
        NSURL *library = [temporaryRoot URLByAppendingPathComponent:@"Library"];
        NSURL *database = [library URLByAppendingPathComponent:@"Database"];

        /* The real entry point rejects a group URL outside the system group directory. */
        assert(check_bluetooth_group());
        assert(inspect_cache(temporaryRoot) == ENOENT);
        assert([fm createDirectoryAtURL:library withIntermediateDirectories:NO attributes:nil error:nil]);
        assert(inspect_cache(temporaryRoot) == 0);
        assert(![fm fileExistsAtPath:database.path]);

        assert([fm createDirectoryAtURL:database withIntermediateDirectories:NO attributes:nil error:nil]);
        NSURL *sentinel = [database URLByAppendingPathComponent:@"pairing-test-data"];
        NSData *data = [@"existing fixture" dataUsingEncoding:NSUTF8StringEncoding];
        assert([data writeToURL:sentinel atomically:NO]);
        struct stat before, after;
        assert(stat(sentinel.fileSystemRepresentation, &before) == 0);
        assert(inspect_cache(temporaryRoot) == 0);
        assert(stat(sentinel.fileSystemRepresentation, &after) == 0 && before.st_ino == after.st_ino);
        assert([[NSData dataWithContentsOfURL:sentinel] isEqual:data]);

        if (getuid() != 0) {
            assert(chmod(library.fileSystemRepresentation, 0400) == 0);
            assert(inspect_cache(temporaryRoot) == EACCES);
            assert(chmod(library.fileSystemRepresentation, 0700) == 0);
        }
        assert([fm removeItemAtURL:database error:nil]);
        assert(symlink("..", database.fileSystemRepresentation) == 0);
        assert(inspect_cache(temporaryRoot) == ENOTDIR);
        assert([fm removeItemAtURL:temporaryRoot error:nil]);
        puts("PASS: existing group only, missing directory, access denial, preserved data, symlink");
    }
    return 0;
}

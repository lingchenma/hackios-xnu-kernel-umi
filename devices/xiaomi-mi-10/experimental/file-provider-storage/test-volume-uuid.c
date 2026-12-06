/* Mount both volumes of an attached test disk read-only and check ATTR_VOL_UUID.
 * Pass the test disk's BSD path and the two UUIDs read from the image. */
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <uuid/uuid.h>

static int check_volume(const char *mountpoint, const char *source, const uuid_t expected)
{
    struct attrlist attrs = {
        .bitmapcount = ATTR_BIT_MAP_COUNT,
        .volattr = ATTR_VOL_INFO | ATTR_VOL_UUID,
    };
    struct {
        uint32_t length;
        uuid_t uuid;
    } result = {0};
    struct statfs fs;
    if (statfs(mountpoint, &fs) || strcmp(fs.f_mntonname, mountpoint) ||
        strcmp(fs.f_mntfromname, source) || strcmp(fs.f_fstypename, "apfs") ||
        !(fs.f_flags & MNT_RDONLY)) {
        fprintf(stderr, "FP disk: expected read-only mount for %s\n", source);
        return 1;
    }
    if (getattrlist(mountpoint, &attrs, &result, sizeof(result), 0)) {
        perror("getattrlist ATTR_VOL_UUID");
        return 1;
    }
    if (result.length != sizeof(result)) return 1;
    uuid_string_t actual, wanted;
    uuid_unparse_upper(result.uuid, actual);
    uuid_unparse_upper(expected, wanted);
    fprintf(stderr, "FP disk: %s volume UUID %s expected %s\n", source, actual, wanted);
    return uuid_compare(result.uuid, expected) != 0;
}

int main(int argc, char **argv)
{
    uuid_t expected[2];
    if (argc != 4 || strncmp(argv[1], "/dev/disk", 9) || !argv[1][9] ||
        strspn(argv[1] + 9, "0123456789") != strlen(argv[1] + 9) ||
        uuid_parse(argv[2], expected[0]) || uuid_parse(argv[3], expected[1]) ||
        uuid_is_null(expected[0]) || uuid_is_null(expected[1]) || !uuid_compare(expected[0], expected[1])) {
        fprintf(stderr, "Supply /dev/diskN and two distinct UUIDs from the isolated image.\n");
        return 2;
    }
    char dir[] = "/private/var/tmp/umi-volume-id.XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    int result = 0;
    for (int i = 0; i < 2; i++) {
        char source[MAXPATHLEN];
        if (snprintf(source, sizeof(source), "%s,v=%d", argv[1], i) >= (int)sizeof(source)) {
            result = 1;
            break;
        }
        if (mount("apfs", dir, MNT_RDONLY | MNT_NOSUID | MNT_NODEV | MNT_NOEXEC, source)) {
            perror("mount isolated APFS volume");
            result = 1;
            break;
        }
        result |= check_volume(dir, source, expected[i]);
        if (unmount(dir, 0)) { perror("unmount"); return 1; }
    }
    if (rmdir(dir)) { perror("rmdir"); result = 1; }
    fprintf(stderr, "FP disk: two-volume UUID check %s\n", result ? "FAIL" : "PASS");
    return result;
}

/* Exercise the second APFS container on the temporary boot RAM disk only.
 * The first container supplies the boot helper. Neither path selects UFS. */
#include <sys/mount.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char device[] = "/dev/md1,c=1";
static const char marker[] = "umi-fp-apfs-independent-v1\n";
static const char contents[] = "download contents after remount\n";

static int read_exact(int dir, const char *name, const char *expected)
{
    unsigned char buf[128];
    size_t size = strlen(expected);
    int err = 0;
    size_t used = 0;
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return -1;
    while (used < sizeof(buf)) {
        ssize_t count = read(fd, buf + used, sizeof(buf) - used);
        if (count > 0) { used += (size_t)count; continue; }
        if (!count) break;
        if (errno == EINTR) continue;
        err = errno;
        break;
    }
    if (close(fd) && !err) err = errno;
    if (!err && (used != size || used == sizeof(buf) || memcmp(expected, buf, size))) err = EIO;
    errno = err;
    return err ? -1 : 0;
}

static int write_sample(int root, const char **step)
{
    *step = "mkdir Downloads";
    if (mkdirat(root, "Downloads", 0700)) return -1;
    *step = "open Downloads";
    int dir = openat(root, "Downloads", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (dir < 0) return -1;
    *step = "create sample.tmp";
    int fd = openat(dir, "sample.tmp", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    int err = fd < 0 ? errno : 0;
    if (fd >= 0) {
        size_t off = 0;
        *step = "write sample.tmp";
        while (off < sizeof(contents) - 1) {
            ssize_t n = write(fd, contents + off, sizeof(contents) - 1 - off);
            if (n > 0) { off += (size_t)n; continue; }
            if (n < 0 && errno == EINTR) continue;
            err = n < 0 ? errno : EIO;
            break;
        }
        if (!err) { *step = "fsync sample.tmp"; if (fsync(fd)) err = errno; }
        if (close(fd) && !err) { *step = "close sample.tmp"; err = errno; }
    }
    if (!err) {
        *step = "rename sample.tmp";
        if (renameat(dir, "sample.tmp", dir, "sample.txt")) err = errno;
    }
    if (!err) {
        *step = "read sample.txt";
        if (read_exact(dir, "sample.txt", contents)) err = errno;
    }
    close(dir);
    errno = err;
    return err ? -1 : 0;
}

int main(void)
{
    char at[] = "/private/var/tmp/umi-apfs-test.XXXXXX";
    int root = -1, mounted = 0, made_dir = 0, result = 1;
    const char *step = "temporary mount point";
    struct statfs st;
    /* Let boot-time console traffic subside before the measurements. */
    sleep(20);
    if (!mkdtemp(at)) goto finish;
    made_dir = 1;
    step = "mount requesting read/write";
    if (mount("apfs", at, MNT_NOSUID | MNT_NODEV | MNT_NOEXEC, device)) goto finish;
    mounted = 1;
    step = "verify filesystem";
    if (statfs(at, &st)) goto finish;
    if (strcmp(st.f_fstypename, "apfs")) { errno = ENODEV; goto finish; }
    fprintf(stderr, "FP check: mounted independent APFS readonly=%d\n", !!(st.f_flags & MNT_RDONLY));
    step = "verify fixture identity";
    root = open(at, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (root < 0 || read_exact(root, "fixture-id", marker)) goto finish;
    fprintf(stderr, "FP check: independent APFS fixture identity verified\n");
    if (write_sample(root, &step)) goto finish;
    close(root); root = -1;
    step = "unmount after write";
    if (unmount(at, 0)) goto finish;
    mounted = 0;
    step = "mount again";
    if (mount("apfs", at, MNT_RDONLY | MNT_NOSUID | MNT_NODEV | MNT_NOEXEC, device)) goto finish;
    mounted = 1;
    step = "read back after remount";
    root = open(at, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (root < 0 || read_exact(root, "fixture-id", marker) ||
        read_exact(root, "Downloads/sample.txt", contents)) goto finish;
    result = 0;
finish:
    if (result) fprintf(stderr, "FP check: %s failed errno=%d (%s)\n", step, errno, strerror(errno));
    if (root >= 0) close(root);
    if (mounted && unmount(at, 0)) { perror("unmount test volume"); result = 1; }
    if (made_dir && rmdir(at) && errno != ENOENT) { perror("remove test mount point"); result = 1; }
    fprintf(stderr, "FP check: volume read/write test %s\nFP check: complete\n", result ? "FAIL" : "PASS");
    return result;
}

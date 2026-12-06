/* POSIX I/O on a disposable APFS image, with the same uid/gid as mobile.
 * The verifier runs in the temporary boot profile, with physical media read-only. */
#include <CommonCrypto/CommonDigest.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define REQUIRE(pred) do { if (!(pred)) { \
    fprintf(stderr, "FP check: line %d failed: %s errno=%d\n", __LINE__, #pred, errno); return 1; \
} } while (0)

static int copy_fixture(int to)
{
    int from = open("/redwood/share/test.apfs", O_RDONLY);
    REQUIRE(from >= 0);
    char buf[32768];
    ssize_t n;
    while ((n = read(from, buf, sizeof(buf))) > 0) {
        REQUIRE(write(to, buf, n) == n);
    }
    REQUIRE(n == 0 && close(from) == 0 && fsync(to) == 0);
    return 0;
}

static int check_file(const char *mountpoint, int writable)
{
    REQUIRE(setgroups(0, NULL) == 0 && setgid(501) == 0 && setuid(501) == 0);
    struct statfs fs;
    REQUIRE(statfs(mountpoint, &fs) == 0 && strcmp(fs.f_fstypename, "apfs") == 0);
    REQUIRE(!!(fs.f_flags & MNT_RDONLY) == !writable);
    int root = open(mountpoint, O_RDONLY | O_DIRECTORY);
    REQUIRE(root >= 0);
    unsigned char sample[7901], readback[sizeof(sample)], digest[CC_SHA256_DIGEST_LENGTH];
    int input = open("/redwood/share/sample.ipa", O_RDONLY);
    REQUIRE(input >= 0 && read(input, sample, sizeof(sample)) == sizeof(sample) && close(input) == 0);
    const char *file = "Downloads/UMI-FilePicker-Test.ipa";
    int fd = openat(root, file, writable ? O_RDWR : O_RDONLY);
    REQUIRE(fd >= 0 && pread(fd, readback, sizeof(readback), 0) == sizeof(readback));
    if (writable) {
        REQUIRE(memcmp(readback, sample, sizeof(sample)) != 0);
        REQUIRE(write(fd, sample, sizeof(sample)) == sizeof(sample));
        unsigned char crossing[6];
        REQUIRE(pwrite(fd, "abcdef", 6, 4093) == 6);
        REQUIRE(pread(fd, crossing, sizeof(crossing), 4093) == sizeof(crossing));
        REQUIRE(!memcmp(crossing, "abcdef", sizeof(crossing)));
        REQUIRE(pwrite(fd, sample + 4093, sizeof(crossing), 4093) == sizeof(crossing));
        REQUIRE(fsync(fd) == 0);
        REQUIRE(pwrite(fd, sample, 1, sizeof(sample)) == -1 && errno == EFBIG);
        REQUIRE(close(fd) == 0);
        fd = openat(root, file, O_RDONLY);
        REQUIRE(fd >= 0 && pread(fd, readback, sizeof(readback), 0) == sizeof(readback));
        REQUIRE(openat(root, "private.bin", O_RDWR) == -1 && errno == EACCES);
        int made = mkdirat(root, "Downloads/new-directory", 0755);
        int mkerr = made ? errno : 0;
        int created = openat(root, "Downloads/new-file", O_CREAT | O_EXCL | O_WRONLY, 0644);
        int crerr = created < 0 ? errno : 0;
        if (created >= 0) close(created);
        int renamed = renameat(root, file, root, "Downloads/renamed-test.ipa");
        int rnerr = renamed ? errno : 0;
        fprintf(stderr, "FP check: namespace operations uid=%d mkdir=%d create=%d rename=%d\n",
            getuid(), mkerr, crerr, rnerr);
        if (renamed == 0) REQUIRE(renameat(root, "Downloads/renamed-test.ipa", root, file) == 0);
    } else {
        REQUIRE(openat(root, file, O_RDWR) == -1 && errno == EROFS);
    }
    REQUIRE(memcmp(readback, sample, sizeof(sample)) == 0);
    CC_SHA256(readback, sizeof(readback), digest);
    char hex[65];
    for (size_t i = 0; i < sizeof(digest); ++i) snprintf(hex + 2*i, 3, "%02x", digest[i]);
    REQUIRE(strcmp(hex, "0ff448a6535c54b54dbe6ab0342040f01248a460da2a6f2d17cce43ca931bc2e") == 0);
    fprintf(stderr, "FP check: %s uid=%d APFS %zu bytes SHA256=%s\n",
        writable ? "one write/cross-block pwrite/fsync/reopen" : "read-only remount", getuid(), sizeof(sample), hex);
    REQUIRE(close(fd) == 0 && close(root) == 0);
    return 0;
}

static int run(void)
{
    char img[] = "/private/var/tmp/umi-backing.XXXXXX", at[] = "/private/var/tmp/umi-vfs.XXXXXX";
    sleep(12);
    int fd = mkstemp(img);
    REQUIRE(fd >= 0 && unlink(img) == 0 && !copy_fixture(fd));
    struct stat st;
    REQUIRE(fstat(fd, &st) == 0);
    fprintf(stderr, "FP check: scratch bytes=%lld links=%d uid=%d\n", st.st_size, st.st_nlink, st.st_uid);
    REQUIRE(mkdtemp(at) && chmod(at, 0755) == 0);
    char source[32];
    snprintf(source, sizeof(source), "imagefd=%d", fd);
    for (int writable = 1; writable >= 0; --writable) {
        int flags = MNT_NOSUID | MNT_NODEV | MNT_NOEXEC | (writable ? 0 : MNT_RDONLY);
        REQUIRE(mount("apfs", at, flags, source) == 0);
        pid_t pid = fork();
        REQUIRE(pid >= 0);
        if (!pid) {
            close(fd);
            _exit(check_file(at, writable));
        }
        int status;
        pid_t done;
        do { done = waitpid(pid, &status, 0); } while (done == -1 && errno == EINTR);
        REQUIRE(unmount(at, 0) == 0);
        REQUIRE(done == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    REQUIRE(close(fd) == 0 && rmdir(at) == 0);
    return 0;
}

int main(void)
{
    int status = run();
    fprintf(stderr, "FP check: mounted POSIX write %s\nFP check: complete\n", status ? "FAIL" : "PASS");
    return status;
}

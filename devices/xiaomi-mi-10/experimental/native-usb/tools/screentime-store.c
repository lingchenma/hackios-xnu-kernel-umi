/* Reconcile the two skeleton directories skipped on subsequent UFS boots.
 * Run before launchd. Work as mobile and leave database files to Core Data. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int directory(int parent, const char *name, mode_t mode)
{
    int created = mkdirat(parent, name, mode) == 0;
    if (!created && errno != EEXIST) return -1;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) == -1) {
        close(fd);
        return -1;
    }
    if (st.st_uid != geteuid() || st.st_gid != getegid()) {
        close(fd);
        errno = EPERM;
        return -1;
    }
    if (faccessat(fd, ".", W_OK | X_OK, 0) < 0) {
        close(fd);
        return -1;
    }
    fprintf(stderr, "UMI Screen Time: %s %s\n", name, created ? "created" : "ready");
    return fd;
}

static void inspect_store_file(int directory_fd, const char *name, int check_header)
{
    struct stat st;
    int fd = openat(directory_fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "UMI Screen Time: %s open errno=%d\n", name, errno);
        return;
    }
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        fprintf(stderr, "UMI Screen Time: %s bytes=%lld uid=%u gid=%u mode=%o\n",
                name, (long long)st.st_size, (unsigned)st.st_uid, (unsigned)st.st_gid,
                (unsigned)(st.st_mode & 07777));
        if (check_header) {
            static const char sqlite_header[] = "SQLite format 3";
            char header[sizeof(sqlite_header)];
            ssize_t n = pread(fd, header, sizeof(header), 0);
            fprintf(stderr, "UMI Screen Time: SQLite header=%s\n",
                    n < 0 ? "unreadable" :
                    n == sizeof(header) && memcmp(header, sqlite_header, sizeof(header)) == 0
                    ? "valid" : "missing-or-invalid");
        }
    } else {
        fprintf(stderr, "UMI Screen Time: %s unavailable as regular file\n", name);
    }
    close(fd);
}

int main(int argc, char **argv)
{
    int inspect = argc == 2 && strcmp(argv[1], "--inspect-database") == 0;
    if (argc != 1 && !inspect) return 2;
    if (setgid(501) < 0 || setuid(501) < 0) {
        perror("UMI Screen Time: switch to mobile");
        return 1;
    }
    umask(0);
    int library = open("/private/var/mobile/Library", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (library < 0) {
        perror("UMI Screen Time: mobile Library");
        return 1;
    }
    int support = directory(library, "Application Support", 0755);
    if (support < 0) {
        perror("UMI Screen Time: Application Support");
        close(library);
        return 1;
    }
    int store = directory(support, "com.apple.remotemanagementd", 0700);
    if (store < 0) {
        perror("UMI Screen Time: store");
    } else {
        if (inspect) {
            inspect_store_file(store, "RMAdminStore-Local.sqlite", 1);
            inspect_store_file(store, "RMAdminStore-Local.sqlite-wal", 0);
            inspect_store_file(store, "RMAdminStore-Local.sqlite-shm", 0);
        }
        close(store);
    }
    close(support);
    close(library);
    return store < 0;
}

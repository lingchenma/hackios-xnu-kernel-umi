/* Exercise iOS 16.5's APFS engine on a private copy of the supplied fixture.
 * argv[1] is make-test-volume.py's output and argv[2] is the test IPA.
 * This program opens input paths read-only and accepts regular files only. */
#include <CommonCrypto/CommonDigest.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef void *Node;
struct Attributes {
    uint64_t reserved, valid, reserved2;
    uint32_t type, mode;
    uint64_t remaining[32];
};
struct Scan {
    uint64_t volume;
    unsigned char remaining[4088];
};
/* Version-specific prefix. Verify the named HFS reference slots before calling
 * APFS. Function signatures follow Apple's livefiles_hfs_plugin implementation. */
struct Operations {
    uint64_t version;
    int (*init)(void);
    void (*fini)(void);
    int (*taste)(int);
    int (*mount)(int, uint64_t, uint64_t, const void *, Node *);
    int (*sync)(Node);
    int (*unmount)(Node, int);
    void *filesystem_attributes[2];
    int (*getattr)(Node, struct Attributes *);
    void *setattr;
    int (*lookup)(Node, const char *, Node *);
    int (*reclaim)(Node, int);
    void *readlink;
    int (*read)(Node, uint64_t, size_t, void *, size_t *);
    int (*write)(Node, uint64_t, size_t, const void *, size_t *);
    int (*create)(Node, const char *, const struct Attributes *, Node *);
    int (*mkdir)(Node, const char *, const struct Attributes *, Node *);
    void *symlink, *remove, *rmdir;
    int (*rename)(Node, Node, const char *, Node, Node, const char *, uint32_t);
    void *unused[9];
    int (*scan)(int, const struct Scan *, struct Scan *);
};

static const char plugins[] = "/System/Library/PrivateFrameworks/UserFS.framework/PlugIns";
static const char marker[] = "umi-fp-apfs-independent-v1\n";
static const char filename[] = "UMI-FilePicker-Test.ipa";

static const struct Operations *load_plugin(const char *name, void **library)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/livefiles_%s.dylib", plugins, name);
    *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!*library) return NULL;
    void (*entry)(const struct Operations **) = dlsym(*library, "livefiles_plugin_init");
    const struct Operations *ops = NULL;
    if (entry) entry(&ops);
    return ops;
}

static const struct Operations *validated_operations(void)
{
    void *hfs = NULL, *apfs = NULL;
    const struct Operations *ref = load_plugin("hfs", &hfs);
    const struct Operations *ops = load_plugin("apfs", &apfs);
    if (!ref || !ops || ref->version != UINT64_C(0x100000000) || ops->version != ref->version) return NULL;
#define MATCH(field, name) if (!ops->field || !ref->field || (void *)ref->field != dlsym(hfs, "LFHFS_" #name)) return NULL
    MATCH(init, Init);
    MATCH(fini, Fini);
    MATCH(taste, Taste);
    MATCH(scan, ScanVols);
    MATCH(mount, Mount);
    MATCH(unmount, Unmount);
    MATCH(sync, Sync);
    MATCH(getattr, GetAttr);
    MATCH(lookup, Lookup);
    MATCH(reclaim, Reclaim);
    MATCH(read, Read);
    MATCH(write, Write);
    MATCH(create, Create);
    MATCH(mkdir, MkDir);
    MATCH(rename, Rename);
#undef MATCH
    return ops;
}

static int open_volume(const struct Operations *ops, int fd, Node *root)
{
    struct Scan req = {0}, reply = {0};
    int e = ops->taste(fd);
    if (!e) e = ops->scan(fd, &req, &reply);
    if (!e) e = ops->mount(fd, reply.volume, 0, NULL, root);
    return e;
}

static int check_bytes(const struct Operations *ops, Node file, const void *data, size_t size)
{
    unsigned char buf[7902];
    if (size >= sizeof(buf)) return EINVAL;
    size_t nr = 0;
    int e = ops->read(file, 0, sizeof(buf), buf, &nr);
    if (!e && (nr != size || memcmp(buf, data, size))) e = EIO;
    return e;
}

static int exercise(const struct Operations *ops, const char *image, const unsigned char *ipa, size_t size)
{
    int fd = open(image, O_RDWR | O_NOFOLLOW);
    if (fd < 0) return errno;
    int e = ops->init();
    if (e) { close(fd); return e; }
    const char *step = NULL;
    Node root = NULL, file = NULL, dir = NULL;
    struct Attributes seed = {0}, attrs = {0};
    size_t written = 0;
#define RUN(label, fn) do { step = (label); e = (fn); if (e) goto done; } while (0)
    RUN("mount private copy", open_volume(ops, fd, &root));
    RUN("lookup fixture-id", ops->lookup(root, "fixture-id", &file));
    RUN("verify fixture-id", check_bytes(ops, file, marker, sizeof(marker) - 1));
    RUN("read seed attributes", ops->getattr(file, &seed));
    if (!(seed.valid & 2) || (seed.mode & 0777) != 0644) { e = EINVAL; goto done; }
    RUN("release seed", ops->reclaim(file, 0));
    file = NULL;
    attrs.valid = 2; /* UVFS_FA_VALID_MODE in 20F66 */
    attrs.mode = 0755;
    RUN("mkdir Downloads", ops->mkdir(root, "Downloads", &attrs, &dir));
    attrs.mode = 0644;
    RUN("create sample.tmp", ops->create(dir, "sample.tmp", &attrs, &file));
    RUN("write IPA", ops->write(file, 0, size, ipa, &written));
    if (written != size) { e = EIO; goto done; }
    RUN("sync IPA", ops->sync(file));
    RUN("rename IPA", ops->rename(dir, file, "sample.tmp", dir, NULL, filename, 0));
    RUN("release IPA", ops->reclaim(file, 0));
    file = NULL;
    RUN("release Downloads", ops->reclaim(dir, 0));
    dir = NULL;
    RUN("sync volume", ops->sync(root));
    RUN("unmount", ops->unmount(root, 0));
    root = NULL;
    if (fsync(fd)) { step = "fsync private image"; e = errno; goto done; }
    if (close(fd)) { fd = -1; step = "close private image"; e = errno; goto done; }
    fd = open(image, O_RDWR | O_NOFOLLOW);
    if (fd < 0) { step = "reopen private image"; e = errno; goto done; }
    RUN("remount", open_volume(ops, fd, &root));
    RUN("lookup Downloads", ops->lookup(root, "Downloads", &dir));
    RUN("lookup IPA", ops->lookup(dir, filename, &file));
    RUN("compare every byte after remount", check_bytes(ops, file, ipa, size));
    Node old = NULL;
    int old_error = ops->lookup(dir, "sample.tmp", &old);
    if (old) ops->reclaim(old, 0);
    if (old_error != ENOENT) { step = "old filename after rename"; e = EIO; }
done:
    if (file) ops->reclaim(file, 0);
    if (dir) ops->reclaim(dir, 0);
    if (root) {
        int last = ops->unmount(root, 0);
        if (!e && last) { e = last; step = "final unmount"; }
    }
    if (fd >= 0) close(fd);
    ops->fini();
    if (e) fprintf(stderr, "%s failed (%d)\n", step, e);
    return e;
#undef RUN
}

static int read_input(const char *path, unsigned char *dst, size_t size)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno;
    struct stat st;
    int e = 0;
    if (fstat(fd, &st)) e = errno;
    else if (!S_ISREG(st.st_mode) || st.st_size != (off_t)size) e = EINVAL;
    size_t pos = 0;
    while (!e && pos < size) {
        ssize_t n = read(fd, dst + pos, size - pos);
        if (n > 0) pos += (size_t)n;
        else if (!n) e = EIO;
        else if (errno != EINTR) e = errno;
    }
    close(fd);
    return e;
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: %s SEED.apfs UMI-FilePicker-Test.ipa\n", argv[0]); return 2; }
    unsigned char ipa[7901], digest[CC_SHA256_DIGEST_LENGTH];
    char hex[65];
    if (read_input(argv[2], ipa, sizeof(ipa))) return 1;
    CC_SHA256(ipa, (CC_LONG)sizeof(ipa), digest);
    for (size_t i = 0; i < sizeof(digest); ++i) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    if (strcmp(hex, "0ff448a6535c54b54dbe6ab0342040f01248a460da2a6f2d17cce43ca931bc2e")) return 1;

    size_t size = 8 * 1024 * 1024;
    unsigned char *raw = malloc(size);
    if (!raw) return 1;
    int e = read_input(argv[1], raw, size);
    if (!e && memcmp(raw + 32, "NXSB", 4)) e = EINVAL;
    char path[] = "/private/var/tmp/umi-apfs-test.XXXXXX";
    int fd = e ? -1 : mkstemp(path);
    if (fd < 0) { free(raw); return 1; }
    size_t pos = 0;
    while (pos < size) {
        ssize_t n = write(fd, raw + pos, size - pos);
        if (n > 0) pos += (size_t)n;
        else if (n < 0 && errno == EINTR) continue;
        else { e = n < 0 ? errno : EIO; break; }
    }
    free(raw);
    if (close(fd) && !e) e = errno;
    const struct Operations *ops = validated_operations();
    if (!ops) e = ENOTSUP;
    if (!e) e = exercise(ops, path, ipa, sizeof(ipa));
    if (unlink(path) && !e) e = errno;
    fprintf(stderr, "APFS test %s (%d)\n", e ? "FAIL" : "PASS", e);
    return e ? 1 : 0;
}

/*
 * "On My iPhone" (File Provider Local Storage) on the UMI's HFS /private/var.
 *
 * At first unlock fileproviderd loads the user's File Provider libraries from the volume that
 * holds the home directory, and only from an eligible one. FileProviderDaemon's check (20F66,
 * unslid 0x1c3c89a40) takes the volume's struct statfs and refuses read-only and non-local
 * volumes, then anything whose f_fstypename is not "apfs":
 *
 *     if (strcasecmp("apfs", sfs->f_fstypename) != 0) { log "Non-eligible device …: non-apfs"; return 0; }
 *
 * This port keeps /private/var on a writable local HFS volume (/dev/ufs_data), so the home
 * library was skipped, Local Storage stayed "disabled" with no root URL, and neither Files nor
 * the document picker offered "On My iPhone".
 *
 * Loaded into fileproviderd only (etc/inject.conf). The call goes through the cache's GOT slot for
 * strcasecmp; that slot is pointed at a wrapper which answers "equal" for exactly one case: the
 * call returns to that check, compares "apfs" with "hfs", and the statfs is the /private/var
 * mount (f_mntonname follows f_fstypename at +16). Every other strcasecmp call, in this process
 * or any other, is the original. The slot, its current value and the check's code are verified
 * first; anything unexpected leaves fileproviderd untouched.
 *
 * Second, the Local Storage extension (LocalStorageFileProvider) and fileproviderd query APFS-only
 * file controls ('J' group, e.g. ffsctl(fd, _IOR('J', 71, uint64_t)) for a file's purgeable flags).
 * They accept ENOTSUP or EPERM as "not available here", but HFS answers ENOTTY, which the
 * extension treats as fatal: building the root item failed (itemForItemID, FP -1005), so Files
 * showed "On My iPhone" without "New Folder" and Save to Files kept "Save" greyed out. The
 * interposed fsctl/ffsctl below turn exactly that answer (a 'J' command, ENOTTY, on the HFS
 * /private/var) into ENOTSUP; every other result is passed through unchanged.
 *
 * Third, the cause of the FP -1005 (traced on the device): FileProvider's fpfs_fgetfileattrs first asks
 * fpfs_fget_parent_syncroot for the item's sync-root ancestor, ffsctl(fd, _IOR('J', 74, uint64_t)), and
 * fails outright on any error. HFS answers ENOTTY, so every item of Local Storage, the root included,
 * failed with POSIX 25 and the extension reported -1005. FileProvider reaches ffsctl through a branch
 * island (adrp/add/br straight to libsystem_kernel), not a GOT slot, so the island is pointed at
 * umi_ffsctl, which answers the two sync-root queries ('J' 74 parent, 'J' 72 the item itself) on the
 * HFS /private/var with "none" (0), as APFS does for a tree without a sync root.
 */
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <os/log.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/ioccom.h>
#include <sys/mount.h>
#include <unistd.h>

extern const void *_dyld_get_shared_cache_range(size_t *length);

/* ---- APFS-only file controls on the HFS /private/var: ENOTTY -> ENOTSUP ---- */

static uintptr_t slide;
static int (*real_ffsctl)(int, unsigned long, void *, unsigned int);
static int (*real_fsctl)(const char *, unsigned long, void *, unsigned int);
static int (*real_fcntl)(int, int, ...);
static int (*real_ioctl)(int, unsigned long, ...);

static int
var_hfs(const struct statfs *sfs)
{
	return strcmp(sfs->f_fstypename, "hfs") == 0 && strncmp(sfs->f_mntonname, "/private/var", 13) == 0;
}

/* Where a call came from, as an unslid cache address when it is inside the cache. */
static unsigned long
caller(uintptr_t ra)
{
	return (unsigned long)(ra - slide);
}

static void
note_enotty(const char *what, unsigned long cmd, int translated, uintptr_t ra)
{
	static unsigned logged;
	if (logged++ < 48) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: %{public}s %#lx ENOTTY%{public}s (caller %#lx)", what, cmd,
		    translated ? " -> ENOTSUP (APFS control on HFS /private/var)" : "", caller(ra));
	}
}

static int
translate(int is_apfs_cmd, int on_var_hfs)
{
	if (is_apfs_cmd && on_var_hfs) {
		errno = ENOTSUP;
		return 1;
	}
	errno = ENOTTY;
	return 0;
}

#define APFS_GET_SYNCROOT         0x40044a48UL    /* _IOR('J', 72, uint32_t): is this a sync root */
#define APFS_GET_PARENT_SYNCROOT  0x40084a4aUL    /* _IOR('J', 74, uint64_t): nearest sync-root ancestor */

static int
umi_ffsctl(int fd, unsigned long cmd, void *data, unsigned int options)
{
	uintptr_t ra = (uintptr_t)__builtin_return_address(0);
	int ret = real_ffsctl ? real_ffsctl(fd, cmd, data, options) : ffsctl(fd, cmd, data, options);
	if (ret == -1 && errno == ENOTTY) {
		struct statfs sfs;
		int hfs = fstatfs(fd, &sfs) == 0 && var_hfs(&sfs);
		if (hfs && data != NULL && (cmd == APFS_GET_SYNCROOT || cmd == APFS_GET_PARENT_SYNCROOT)) {
			static unsigned answered;
			memset(data, 0, IOCPARM_LEN(cmd));
			if (answered++ < 4) {
				os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl %#lx on HFS /private/var: no sync root (caller %#lx)",
				    cmd, caller(ra));
			}
			errno = 0;
			return 0;
		}
		note_enotty("ffsctl", cmd, translate(IOCGROUP(cmd) == 'J', hfs), ra);
	}
	return ret;
}

static int
umi_fsctl(const char *path, unsigned long cmd, void *data, unsigned int options)
{
	uintptr_t ra = (uintptr_t)__builtin_return_address(0);
	int ret = real_fsctl ? real_fsctl(path, cmd, data, options) : fsctl(path, cmd, data, options);
	if (ret == -1 && errno == ENOTTY) {
		struct statfs sfs;
		int hfs = path != NULL && statfs(path, &sfs) == 0 && var_hfs(&sfs);
		note_enotty("fsctl", cmd, translate(IOCGROUP(cmd) == 'J', hfs), ra);
	}
	return ret;
}

/* fcntl and ioctl: only watched (an ENOTTY is logged with its caller), never changed. */
static int
umi_fcntl(int fd, int cmd, ...)
{
	uintptr_t ra = (uintptr_t)__builtin_return_address(0);
	va_list ap;
	va_start(ap, cmd);
	void *arg = va_arg(ap, void *);
	va_end(ap);
	int ret = real_fcntl ? real_fcntl(fd, cmd, arg) : fcntl(fd, cmd, arg);
	if (ret == -1 && errno == ENOTTY) {
		note_enotty("fcntl", (unsigned long)cmd, 0, ra);
	}
	return ret;
}

static int
umi_ioctl(int fd, unsigned long cmd, ...)
{
	uintptr_t ra = (uintptr_t)__builtin_return_address(0);
	va_list ap;
	va_start(ap, cmd);
	void *arg = va_arg(ap, void *);
	va_end(ap);
	int ret = real_ioctl ? real_ioctl(fd, cmd, arg) : ioctl(fd, cmd, arg);
	if (ret == -1 && errno == ENOTTY && cmd != TIOCGWINSZ) {
		note_enotty("ioctl", cmd, 0, ra);
	}
	return ret;
}

__attribute__((used, section("__DATA,__interpose")))
static const struct { const void *replacement, *original; } umi_interpose[] = {
	{ (const void *)umi_ffsctl, (const void *)ffsctl },
	{ (const void *)umi_fsctl, (const void *)fsctl },
	{ (const void *)umi_fcntl, (const void *)fcntl },
	{ (const void *)umi_ioctl, (const void *)ioctl },
};

/* One uniqued GOT slot of the 20F66 cache (unslid address), checked to hold `name`, pointed at `wrapper`. */
static void *
patch_got(uintptr_t unslid, const char *name, void *wrapper)
{
	uintptr_t *slot = (uintptr_t *)(unslid + slide);
	void *expected = dlsym(RTLD_DEFAULT, name);
	if (expected == NULL || *slot != (uintptr_t)expected) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: GOT slot %#lx holds %#lx, not %{public}s %p: left alone",
		    (unsigned long)unslid, (unsigned long)*slot, name, expected);
		return NULL;
	}
	vm_address_t page = (vm_address_t)slot & ~(vm_address_t)(vm_page_size - 1);
	kern_return_t kr = vm_protect(mach_task_self(), page, vm_page_size, FALSE,
	    VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
	if (kr != KERN_SUCCESS) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: cannot make GOT page of %{public}s writable (%d)", name, kr);
		return NULL;
	}
	*slot = (uintptr_t)wrapper;
	vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ);
	return expected;
}

#define CACHE_BASE              0x180000000UL   /* the 20F66 cache's unslid base */
#define GOT_STRCASECMP          0x1daddcd88UL   /* the uniqued GOT slot FileProviderDaemon's stub loads */
#define ELIGIBLE_CALL           0x1c3c89b14UL   /* bl strcasecmp stub in the eligibility check */
#define ELIGIBLE_RETURN         (ELIGIBLE_CALL + 4)
#define APFS_STRING             0x1c3d0f366UL   /* "apfs", passed as the first argument */

static int (*real_strcasecmp)(const char *, const char *);
static uintptr_t eligible_return;
static unsigned granted;

static int
umi_strcasecmp(const char *a, const char *b)
{
	if ((uintptr_t)__builtin_return_address(0) == eligible_return && a != NULL && b != NULL &&
	    real_strcasecmp(a, "apfs") == 0 && real_strcasecmp(b, "hfs") == 0 &&
	    strncmp(b + MFSTYPENAMELEN, "/private/var", 13) == 0) {
		if (granted++ < 4) {
			os_log(OS_LOG_DEFAULT, "UMI FileProvider: /private/var (hfs) accepted as the home library volume");
		}
		return 0;
	}
	return real_strcasecmp(a, b);
}

/* The check, as disassembled from 20F66: x0 = "apfs" (adrp/add), x1 = sfs + 0x48, bl stub. */
static int
check_code_matches(void)
{
	const uint32_t *code = (const uint32_t *)(ELIGIBLE_CALL - 12 + slide);
	static const uint32_t expected[] = {
		0x91012041,     /* add  x1, x2, #0x48           (f_fstypename) */
		0xd0000420,     /* adrp x0, 0x1c3d0f000 */
		0x910d9800,     /* add  x0, x0, #0x366          ("apfs") */
		0x9401f999,     /* bl   0x1c3d08178             (strcasecmp stub) */
	};
	for (unsigned i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
		if (code[i] != expected[i]) {
			os_log(OS_LOG_DEFAULT, "UMI FileProvider: eligibility code differs at +%u (%#x): left alone", i, code[i]);
			return 0;
		}
	}
	return strcmp((const char *)(APFS_STRING + slide), "apfs") == 0;
}

/*
 * The branch island FileProvider's fpfs_* functions use for ffsctl (20F66, unslid):
 *     adrp x16, 0x1c1857000; add x16, x16, #0xf88; br x16      (ffsctl in libsystem_kernel)
 * It is rewritten to the same three-instruction form aimed at umi_ffsctl. The island page holds other
 * islands, so it must not stop being executable while code may run from it: the protection changes are
 * the mach_vm_protect trap issued from here, the words are plain stores and the window is a few
 * instructions (sys_icache_invalidate lives in libsystem_platform).
 */
#define ISLAND_FFSCTL           0x1a25742b8UL
#define FFSCTL_STUB             0x1c1857f88UL

static kern_return_t
trap_vm_protect(mach_port_t task, uintptr_t addr, uintptr_t size, int prot)
{
	register uintptr_t x0 __asm__("x0") = task;
	register uintptr_t x1 __asm__("x1") = addr;
	register uintptr_t x2 __asm__("x2") = size;
	register uintptr_t x3 __asm__("x3") = 0;
	register uintptr_t x4 __asm__("x4") = (uintptr_t)prot;
	register intptr_t x16 __asm__("x16") = -14;     /* _kernelrpc_mach_vm_protect_trap */
	__asm__ volatile("svc #0x80" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x16) : "memory", "cc");
	return (kern_return_t)x0;
}

static void
install_ffsctl_island(void)
{
	volatile uint32_t *island = (volatile uint32_t *)(ISLAND_FFSCTL + slide);
	static const uint32_t expected[3] = { 0xf00f9710, 0x913e2210, 0xd61f0200 };
	if (real_ffsctl == NULL || (uintptr_t)real_ffsctl != FFSCTL_STUB + slide) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl not at the expected address: island left alone");
		return;
	}
	for (int i = 0; i < 3; i++) {
		if (island[i] != expected[i]) {
			os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl island differs at +%d (%#x): left alone", i, island[i]);
			return;
		}
	}
	uintptr_t pc = (uintptr_t)island, target = (uintptr_t)umi_ffsctl;
	intptr_t pages = ((intptr_t)(target & ~0xfffUL) - (intptr_t)(pc & ~0xfffUL)) >> 12;
	if (pages < -(1L << 20) || pages >= (1L << 20)) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: umi_ffsctl out of adrp range: island left alone");
		return;
	}
	uint32_t words[3] = {
		0x90000010u | ((uint32_t)(pages & 3) << 29) | ((uint32_t)((pages >> 2) & 0x7ffff) << 5),  /* adrp x16 */
		0x91000210u | ((uint32_t)(target & 0xfff) << 10),                                         /* add x16, x16 */
		0xd61f0200u,                                                                               /* br x16 */
	};
	uintptr_t page = pc & ~(uintptr_t)(vm_page_size - 1);
	if (pc + 12 > page + vm_page_size) {
		return;
	}
	mach_port_t task = mach_task_self();
	void (*flush)(void *, size_t) = sys_icache_invalidate;
	kern_return_t kr = trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
	if (kr != KERN_SUCCESS) {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl island page not writable (%d)", kr);
		return;
	}
	island[0] = words[0];
	island[1] = words[1];
	island[2] = words[2];
	flush((void *)page, vm_page_size);
	if (trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_EXECUTE) != KERN_SUCCESS) {
		_exit(1);
	}
	os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl island now reaches the sync-root answer");
}

#define GOT_FFSCTL              0x1daddae00UL
#define GOT_FSCTL               0x1daddaf90UL
#define GOT_FCNTL               0x1daddad80UL
#define GOT_IOCTL               0x1daddb3d8UL

static void
install_strcasecmp_hook(void)
{
	if (!check_code_matches()) {
		return;
	}
	/* the wrapper's targets first: it may be called the moment the slot changes */
	real_strcasecmp = (int (*)(const char *, const char *))dlsym(RTLD_DEFAULT, "strcasecmp");
	eligible_return = ELIGIBLE_RETURN + slide;
	if (real_strcasecmp == NULL || patch_got(GOT_STRCASECMP, "strcasecmp", (void *)umi_strcasecmp) == NULL) {
		return;
	}
	os_log(OS_LOG_DEFAULT, "UMI FileProvider: HFS /private/var eligibility hook installed");
}

__attribute__((constructor))
static void
umi_fileprovider_init(void)
{
	size_t length = 0;
	const void *cache = _dyld_get_shared_cache_range(&length);
	const char *name = getprogname();
	int daemon = name != NULL && strcmp(name, "fileproviderd") == 0;
	int extension = name != NULL && strcmp(name, "LocalStorageFileProvider") == 0;

	if (cache == NULL || (!daemon && !extension) || getenv("UMI_FILEPROVIDER_OFF") != NULL) {
		return;
	}
	slide = (uintptr_t)cache - CACHE_BASE;
	os_log(OS_LOG_DEFAULT, "UMI FileProvider: loaded into %{public}s", name);
	/* the calls made from inside the cache (FileProvider, FileProviderDaemon) go through these slots */
	/* dlsym answers with this library's interposed umi_ffsctl, so the forward target is the syscall stub
	 * itself (20F66 unslid 0x1c1857f88: mov x16, #245; svc #0x80; b.lo ...), checked word for word */
	static const uint32_t ffsctl_stub[4] = { 0xd2801eb0, 0xd4001001, 0x540000e3, 0xa9bf7bfd };
	const uint32_t *stub = (const uint32_t *)(FFSCTL_STUB + slide);
	if (memcmp(stub, ffsctl_stub, sizeof(ffsctl_stub)) == 0) {
		real_ffsctl = (int (*)(int, unsigned long, void *, unsigned int))(uintptr_t)stub;
	} else {
		os_log(OS_LOG_DEFAULT, "UMI FileProvider: ffsctl stub not as expected");
	}
	real_fsctl = (int (*)(const char *, unsigned long, void *, unsigned int))dlsym(RTLD_DEFAULT, "fsctl");
	real_fcntl = (int (*)(int, int, ...))dlsym(RTLD_DEFAULT, "fcntl");
	real_ioctl = (int (*)(int, unsigned long, ...))dlsym(RTLD_DEFAULT, "ioctl");
	patch_got(GOT_FFSCTL, "ffsctl", (void *)umi_ffsctl);
	patch_got(GOT_FSCTL, "fsctl", (void *)umi_fsctl);
	patch_got(GOT_FCNTL, "fcntl", (void *)umi_fcntl);
	patch_got(GOT_IOCTL, "ioctl", (void *)umi_ioctl);
	install_ffsctl_island();
	if (daemon) {
		install_strcasecmp_hook();
	}
}
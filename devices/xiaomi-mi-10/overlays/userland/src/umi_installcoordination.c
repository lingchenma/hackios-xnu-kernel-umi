/*
 * App installation on the UMI's unencrypted HFS /private/var: data-protection classes.
 *
 * installcoordinationd, installd and MobileInstallationHelperService give every directory and file they
 * create a data-protection class, fcntl(F_SETPROTECTIONCLASS), and read it back with
 * F_GETPROTECTIONCLASS. The persistent /private/var here is an HFS volume mounted without content
 * protection, and the kernel's cp_vnode_setclass()/cp_vnode_getclass() answer ENOTSUP (45) there.
 * The daemons treat that as fatal (20F66 logs, 2026-12-06):
 *
 *   installcoordinationd  "Failed to create data directory at … Code=45", exits, launchd restarts it
 *                         every 10 s
 *   installd              "Failed to setclass(4) on directory …" (MobileSystemServices), "Failed to
 *                         create directory … Code=45" (three faults at every start)
 *   MobileInstallationHelperService  "Failed to create per user data dir"
 *
 * This library answers exactly that case -- a protection-class fcntl failing with ENOTSUP on a file of
 * the HFS /private/var -- as success, and F_GETPROTECTIONCLASS as class D (no protection), which is
 * what the files on this volume have. Every other fcntl result is passed through unchanged, the
 * kernel's ENOTSUP stays in place for every other caller, and the library is a no-op as soon as
 * /private/var is mounted with content protection (the call then succeeds on its own).
 *
 * Two ways in, because the calls come from two places:
 *   - the daemons' own executables import fcntl through their GOT: __interpose below;
 *   - the frameworks in the shared cache (MobileSystemServices, MobileInstallation, InstallCoordination,
 *     InstalledContentLibrary) reach fcntl through branch islands (adrp x16/add x16/br x16 straight to
 *     libsystem_kernel), which dyld's interposing does not touch. The four islands those frameworks'
 *     protection-class calls go through (20F66, unslid, found by tracing the calls in the cache) are
 *     re-aimed at umi_fcntl, after checking every word. An island is shared by the code around it; the wrapper is transparent for
 *     every other call, so the other users see the same results as before. An island more than adrp's
 *     +-4 GB away from this library (MobileSystemServices', on the device) goes through the cache's
 *     shared fcntl GOT slot instead, which dyld has already pointed at umi_fcntl.
 * The real fcntl is called at its verified cache address, never through dlsym (a wrapper that reaches
 * itself recurses, as an earlier fileproviderd hook did).
 *
 * Loaded into installcoordinationd, installd and com.apple.MobileInstallationHelperService only
 * (etc/inject.conf); anything unexpected leaves the process untouched. UMI_INSTALLCOORDINATION_OFF=1
 * turns the island part off.
 */
#include <errno.h>
#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <os/log.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fcntl.h>
#include <sys/mount.h>
#include <unistd.h>

#ifndef PROTECTION_CLASS_D
#define PROTECTION_CLASS_D 4
#endif

extern const void *_dyld_get_shared_cache_range(size_t *length);

#define CACHE_BASE      0x180000000UL   /* 20F66 iPhone10,3 dyld_shared_cache_arm64 */
#define FCNTL_ADDR      0x1c18549dcUL   /* _fcntl in libsystem_kernel */

static const struct island {
	uintptr_t   addr;
	uint32_t    adrp;           /* adrp x16, fcntl's page (PC-relative: the same at any slide) */
	const char *user;
} islands[] = {
	{ 0x1d58e6ac4UL, 0xd0f5fb70u, "MobileSystemServices" },  /* setclass on new directories (installd) */
	{ 0x1afb08d24UL, 0x9008ea70u, "MobileInstallation" },    /* getclass */
	{ 0x1a93d97b8UL, 0xf00c23d0u, "InstallCoordination" },   /* get/setclass (4 calls) */
	{ 0x1b68df8e8UL, 0xb0057bb0u, "InstalledContentLibrary" }, /* get/setclass (5 calls): installd's
	                                                          * "Failed to create directory … Code=45" */
};
#define ISLAND_ADD      0x91277210u     /* add x16, x16, #0x9dc */
#define ISLAND_BR       0xd61f0200u     /* br x16 */
/* The cache's shared GOT slot for fcntl (what every image's unused fcntl stub loads); dyld's interposing
 * points it at umi_fcntl in these processes. An island farther than adrp's +-4 GB from this library is
 * re-aimed through it instead: adrp x16, slot page; ldr x16, [x16, #0xd80]; br x16. */
#define GOT_FCNTL       0x1daddad80UL

static int (*real_fcntl)(int, int, ...);
static uintptr_t slide;

static bool
is_unprotected_var_hfs(int fd)
{
	struct statfs sfs;

	if (fstatfs(fd, &sfs) != 0) {
		return false;
	}
	return strcmp(sfs.f_fstypename, "hfs") == 0 && strcmp(sfs.f_mntonname, "/private/var") == 0;
}

static bool
cmd_takes_arg(int cmd)
{
	switch (cmd) {
	case F_GETFD:
	case F_GETFL:
	case F_GETOWN:
	case F_FULLFSYNC:
	case F_BARRIERFSYNC:
	case F_CHKCLEAN:
	case F_FLUSH_DATA:
	case F_GETPROTECTIONCLASS:
	case F_GETPROTECTIONLEVEL:
	case F_SINGLE_WRITER:
		return false;
	default:
		return true;
	}
}

static int
umi_fcntl(int fd, int cmd, ...)
{
	uintptr_t arg = 0;
	bool has_arg = cmd_takes_arg(cmd);
	if (has_arg) {
		va_list ap;
		va_start(ap, cmd);
		arg = va_arg(ap, uintptr_t);
		va_end(ap);
	}

	/* before the constructor has checked the cache: this library's own import, which dyld does not
	 * interpose (the interposing image is left alone) */
	int (*call)(int, int, ...) = real_fcntl != NULL ? real_fcntl : fcntl;
	int ret = has_arg ? call(fd, cmd, arg) : call(fd, cmd);
	if (ret != -1 || errno != ENOTSUP) {
		return ret;
	}
	if (cmd != F_SETPROTECTIONCLASS && cmd != F_GETPROTECTIONCLASS) {
		return ret;
	}
	if (!is_unprotected_var_hfs(fd)) {
		errno = ENOTSUP;
		return -1;
	}

	static unsigned logged = 0;
	if (logged < 8) {
		logged++;
		os_log(OS_LOG_DEFAULT,
		    "UMI install: protection class on the unprotected HFS /private/var: %{public}s %lu -> %{public}s",
		    cmd == F_SETPROTECTIONCLASS ? "set" : "get", (unsigned long)arg,
		    cmd == F_SETPROTECTIONCLASS ? "accepted" : "class D");
	}
	errno = 0;
	return (cmd == F_GETPROTECTIONCLASS) ? PROTECTION_CLASS_D : 0;
}

__attribute__((used)) static struct {
	const void *ours;
	const void *theirs;
} umi_fcntl_interpose __attribute__((section("__DATA,__interpose"))) = {
	(const void *)umi_fcntl,
	(const void *)fcntl,
};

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

/*
 * The island page holds other islands, so it must not stop being executable while code may run from
 * it: the protection changes are the mach_vm_protect trap issued from here, the words are plain stores
 * and the window is a few instructions (sys_icache_invalidate lives in libsystem_platform).
 */
static void
reaim_island(const struct island *is)
{
	volatile uint32_t *island = (volatile uint32_t *)(is->addr + slide);
	if (island[0] != is->adrp || island[1] != ISLAND_ADD || island[2] != ISLAND_BR) {
		os_log(OS_LOG_DEFAULT, "UMI install: %{public}s fcntl island differs (%#x %#x %#x): left alone",
		    is->user, island[0], island[1], island[2]);
		return;
	}
	uintptr_t pc = (uintptr_t)island, target = (uintptr_t)umi_fcntl;
	intptr_t pages = ((intptr_t)(target & ~0xfffUL) - (intptr_t)(pc & ~0xfffUL)) >> 12;
	/* adrp x16, <page>; add x16, x16, #<off> (straight to umi_fcntl) */
	uint32_t second = 0x91000210u | ((uint32_t)(target & 0xfff) << 10);
	const char *how = "directly";
	if (pages < -(1L << 20) || pages >= (1L << 20)) {
		/* too far: through the interposed GOT slot, which is inside the cache */
		uintptr_t slot = GOT_FCNTL + slide;
		if (*(volatile uintptr_t *)slot != target) {
			os_log(OS_LOG_DEFAULT, "UMI install: %{public}s island out of range and the fcntl GOT slot is %#lx: "
			    "left alone", is->user, (unsigned long)*(volatile uintptr_t *)slot);
			return;
		}
		pages = ((intptr_t)(slot & ~0xfffUL) - (intptr_t)(pc & ~0xfffUL)) >> 12;
		second = 0xf9400210u | ((uint32_t)((slot & 0xfff) >> 3) << 10);   /* ldr x16, [x16, #<off>] */
		how = "through the interposed GOT slot";
	}
	uint32_t words[3] = {
		0x90000010u | ((uint32_t)(pages & 3) << 29) | ((uint32_t)((pages >> 2) & 0x7ffff) << 5),  /* adrp x16 */
		second,
		ISLAND_BR,
	};
	uintptr_t page = pc & ~(uintptr_t)(vm_page_size - 1);
	if (pc + 12 > page + vm_page_size) {
		return;
	}
	mach_port_t task = mach_task_self();
	void (*flush)(void *, size_t) = sys_icache_invalidate;
	kern_return_t kr = trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
	if (kr != KERN_SUCCESS) {
		os_log(OS_LOG_DEFAULT, "UMI install: %{public}s island page not writable (%d)", is->user, kr);
		return;
	}
	island[0] = words[0];
	island[1] = words[1];
	island[2] = words[2];
	flush((void *)page, vm_page_size);
	if (trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_EXECUTE) != KERN_SUCCESS) {
		_exit(1);
	}
	os_log(OS_LOG_DEFAULT, "UMI install: %{public}s fcntl island now reaches the protection-class answer (%{public}s)",
	    is->user, how);
}

__attribute__((constructor))
static void
umi_installcoordination_init(void)
{
	const char *name = getprogname();
	if (name == NULL || getenv("UMI_INSTALLCOORDINATION_OFF") != NULL ||
	    (strcmp(name, "installcoordinationd") != 0 && strcmp(name, "installd") != 0 &&
	    strcmp(name, "com.apple.MobileInstallationHelperService") != 0)) {
		return;
	}
	size_t length = 0;
	const void *cache = _dyld_get_shared_cache_range(&length);
	if (cache == NULL) {
		return;
	}
	slide = (uintptr_t)cache - CACHE_BASE;
	/* The libsystem_kernel export, which is what the islands reach; this library's own import has to
	 * agree (it would be umi_fcntl itself if dyld had interposed it). */
	if ((uintptr_t)fcntl != FCNTL_ADDR + slide) {
		os_log(OS_LOG_DEFAULT, "UMI install: fcntl not at the 20F66 address in %{public}s: islands left alone",
		    name);
		return;
	}
	real_fcntl = (int (*)(int, int, ...))(FCNTL_ADDR + slide);
	os_log(OS_LOG_DEFAULT, "UMI install: loaded into %{public}s", name);
	for (size_t i = 0; i < sizeof(islands) / sizeof(islands[0]); i++) {
		reaim_island(&islands[i]);
	}
}

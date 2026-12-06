/*
 * Round-5 diagnostics for "On My iPhone" (test image only, loaded with umi-fileprovider.dylib).
 *
 * In LocalStorageFileProvider:
 *  - every file-system import of the extension (fpfs_*, the libc calls, the Swift errno getter,
 *    POSIXErrorCode(rawValue:), _NSErrorWithFilePathAndErrno, __error) goes through a thunk that logs
 *    failures, with the extension's unslid return address, the path / fd path and errno before and after;
 *  - libsystem_kernel's cerror/cerror_nocancel are replaced (same effect: errno set, -1 returned) so that
 *    every syscall failing with ENOTTY is logged with its number, second/third argument and a backtrace.
 * In both fileproviderd and the extension, os_log arguments are marked public before they are sent,
 * so the "%@" in "[ERROR] %@ %{errno}d" and the -1005 userInfo are readable in the captured syslog.
 */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <mach-o/dyld.h>
#include <os/log.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ucontext.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <unistd.h>

extern const void *_dyld_get_shared_cache_range(size_t *length);

struct trace_entry { unsigned long slot; const char *name; int kind; int path; };
#include "trace_table.h"
extern const uintptr_t umi_thunks[TRACE_COUNT];
extern void umi_cerror_entry(void), umi_cerror_nocancel_entry(void);

static void *real_fn[TRACE_COUNT];
static unsigned logged_fn[TRACE_COUNT];
static unsigned logged_total;
static uintptr_t exe_slide, exe_lo, exe_hi, cache_slide;
static int tracing;

struct frame { uintptr_t lr, a0, a1; int idx, errno_before; };
struct side { unsigned depth, busy; struct frame f[256]; };
static __thread struct side *side_tls;

static struct side *
side(void)
{
	struct side *s = side_tls;
	if (s == NULL) {
		vm_address_t a = 0;
		if (vm_allocate(mach_task_self(), &a, sizeof(*s), VM_FLAGS_ANYWHERE) != KERN_SUCCESS) {
			abort();
		}
		side_tls = s = (struct side *)a;
	}
	return s;
}

/* "image+offset" (unslid for the extension and the cache) */
static const char *
where(uintptr_t a, char *buf, size_t n)
{
	if (a >= exe_lo && a < exe_hi) {
		snprintf(buf, n, "LSFP:%#lx", (unsigned long)(a - exe_slide));
		return buf;
	}
	Dl_info info;
	if (dladdr((void *)a, &info) && info.dli_fname != NULL) {
		const char *b = strrchr(info.dli_fname, '/');
		snprintf(buf, n, "%s+%#lx(%#lx)", b ? b + 1 : info.dli_fname, (unsigned long)(a - (uintptr_t)info.dli_fbase),
		    (unsigned long)(a - cache_slide));
	} else {
		snprintf(buf, n, "%#lx", (unsigned long)a);
	}
	return buf;
}

void *
umi_trace_enter(long idx, uintptr_t lr, uintptr_t a0, uintptr_t a1)
{
	int e = errno;
	struct side *s = side();
	if (s->depth >= sizeof(s->f) / sizeof(s->f[0])) {
		os_log_fault(OS_LOG_DEFAULT, "UMI trace: side stack overflow");
		abort();
	}
	struct frame *f = &s->f[s->depth++];
	f->lr = lr; f->idx = (int)idx; f->errno_before = e; f->a0 = a0; f->a1 = a1;
	errno = e;
	return real_fn[idx];
}

static int
readable(uintptr_t p)
{
	return p >= 0x100000000UL && p < 0x0000800000000000UL;
}

uintptr_t
umi_trace_leave(uintptr_t ret)
{
	int e = errno;
	struct side *s = side();
	struct frame f = s->f[--s->depth];
	const struct trace_entry *t = &trace_table[f.idx];
	int show;
	switch (t->kind) {
	case 1: show = (int)ret == ENOTTY; break;
	case 2: show = (int)f.a0 == ENOTTY; break;
	case 3: show = ret != 0 && *(int *)ret == ENOTTY; break;
	default: show = (int)ret < 0 || (int)ret == ENOTTY || e != f.errno_before; break;
	}
	if (show && !s->busy && logged_fn[f.idx] < 40 && logged_total < 1500) {
		s->busy = 1;
		logged_fn[f.idx]++; logged_total++;
		char at[96], path[MAXPATHLEN] = "";
		uintptr_t arg = t->path == 1 ? f.a1 : f.a0;
		if (t->path == 0 || t->path == 1) {
			if (readable(arg)) {
				strlcpy(path, (const char *)arg, sizeof(path));
			}
		} else if (t->path == 10 && (long)f.a0 >= 0 && (long)f.a0 < 65536) {
			if (fcntl((int)f.a0, F_GETPATH, path) != 0) {
				snprintf(path, sizeof(path), "fd %ld (no path)", (long)f.a0);
			}
		}
		os_log(OS_LOG_DEFAULT, "UMI trace: %{public}s ret=%#lx errno %d->%d a0=%#lx a1=%#lx from %{public}s path=%{public}s",
		    t->name, (unsigned long)ret, f.errno_before, e, (unsigned long)f.a0, (unsigned long)f.a1,
		    where(f.lr, at, sizeof(at)), path);
		s->busy = 0;
	}
	errno = e;
	return f.lr;
}

static int *kernel_errno;

#ifdef UMI_TRACE_TEST
void umi_trace_test_set(unsigned i, void *fn) { real_fn[i] = fn; }
#endif

void
umi_cerror_c(int err, long sysno, uintptr_t a1, uintptr_t a2, long cancelable, uintptr_t fp, uintptr_t lr, uintptr_t fp0)
{
	(void)fp0;
	static unsigned cerror_logged;
	struct side *s = side_tls;
	if (err == ENOTTY && cerror_logged < 80 && (s == NULL || !s->busy)) {
		s = side();
		s->busy = 1;
		cerror_logged++;
		char bt[8][96];
		uintptr_t *frame = (uintptr_t *)fp;
		where(lr, bt[0], sizeof(bt[0]));
		unsigned n = 1;
		for (; n < 8 && frame != NULL && readable((uintptr_t)frame) && ((uintptr_t)frame & 7) == 0; n++) {
			where(frame[1], bt[n], sizeof(bt[n]));
			frame = (uintptr_t *)frame[0];
		}
		for (unsigned i = n; i < 8; i++) {
			bt[i][0] = 0;
		}
		os_log(OS_LOG_DEFAULT, "UMI trace: syscall %ld ENOTTY a1=%#lx a2=%#lx bt %{public}s < %{public}s < %{public}s < %{public}s < %{public}s < %{public}s < %{public}s < %{public}s",
		    sysno, (unsigned long)a1, (unsigned long)a2, bt[0], bt[1], bt[2], bt[3], bt[4], bt[5], bt[6], bt[7]);
		s->busy = 0;
	}
	if (cancelable) {
		pthread_testcancel();
	}
	if (kernel_errno != NULL) {
		*kernel_errno = err;
	}
	errno = err;
}

/* ---- os_log: every argument public (test image only) ---- */

typedef void (*oslog_fn)(void *, os_log_t, os_log_type_t, const char *, uint8_t *, uint32_t);
static oslog_fn real_log[4];

static void
unredact(uint8_t *buf, uint32_t size)
{
	if (buf == NULL || size < 2) {
		return;
	}
	unsigned n = buf[1], o = 2;
	for (unsigned i = 0; i < n && o + 2 <= size; i++) {
		uint8_t d = buf[o], kind = d >> 4;
		uint8_t nd = (uint8_t)((d & ~0x5) | 0x2);
		if (kind != 1 && kind != 7 && nd != d) {
			buf[o] = nd;
		}
		o += 2u + buf[o + 1];
	}
	if (buf[0] & 1) {
		buf[0] &= (uint8_t)~1;
	}
}

#define LOG_WRAPPER(i, nm) \
	static void nm(void *dso, os_log_t log, os_log_type_t type, const char *fmt, uint8_t *buf, uint32_t size) \
	{ unredact(buf, size); real_log[i](dso, log, type, fmt, buf, size); }
LOG_WRAPPER(0, log_impl)
LOG_WRAPPER(1, log_error_impl)
LOG_WRAPPER(2, log_debug_impl)
LOG_WRAPPER(3, log_fault_impl)
static const char *const log_names[4] = { "_os_log_impl", "_os_log_error_impl", "_os_log_debug_impl", "_os_log_fault_impl" };
static void *const log_wrappers[4] = { (void *)log_impl, (void *)log_error_impl, (void *)log_debug_impl, (void *)log_fault_impl };

/* the 20F66 cache's slots holding the os_log entry points (unslid; values are checked before use) */
static const unsigned long cache_log_slots[] = {
	0x1d7659350UL, 0x1d7659358UL, 0x1dab0b420UL, 0x1dadd8ef8UL, 0x1dadd8f10UL, 0x1dadd8f18UL,
	0x1dadd8f20UL, 0x1daddfec0UL, 0x1daddfed8UL, 0x1daddfee0UL, 0x1daddfee8UL,
};

static int
set_slot(uintptr_t *slot, uintptr_t expected, uintptr_t value)
{
	if (*slot != expected) {
		return 0;
	}
	vm_address_t page = (vm_address_t)slot & ~(vm_address_t)(vm_page_size - 1);
	if (vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) != KERN_SUCCESS) {
		return 0;
	}
	*slot = value;
	vm_protect(mach_task_self(), page, vm_page_size, FALSE, VM_PROT_READ);
	return 1;
}

static int
redirect_log_slot(uintptr_t *slot, unsigned *done)
{
	for (int i = 0; i < 4; i++) {
		if (real_log[i] != NULL && *slot == (uintptr_t)real_log[i]) {
			*done += set_slot(slot, (uintptr_t)real_log[i], (uintptr_t)log_wrappers[i]);
			return 1;
		}
	}
	return 0;
}

static void
install_unredact(void)
{
	for (int i = 0; i < 4; i++) {
		real_log[i] = (oslog_fn)dlsym(RTLD_DEFAULT, log_names[i] + 1);
		if (real_log[i] == NULL) {
			return;
		}
	}
	unsigned done = 0;
	for (unsigned i = 0; i < sizeof(cache_log_slots) / sizeof(cache_log_slots[0]); i++) {
		redirect_log_slot((uintptr_t *)(cache_log_slots[i] + cache_slide), &done);
	}
	if (tracing) {
		for (unsigned i = 0; i < MAIN_OSLOG_COUNT; i++) {
			redirect_log_slot((uintptr_t *)(main_oslog[i].slot + exe_slide), &done);
		}
	}
	os_log(OS_LOG_DEFAULT, "UMI trace: os_log made public through %u slots", done);
}

/* ---- cerror ----
 * cerror and cerror_nocancel share one 16 KB text page with mach_vm_protect, the syscall stubs and
 * the kevent/workq stubs, so the page must not run code while it is writable: protection changes go
 * straight to the mach_vm_protect trap (-14) from this library, the words are stored with plain
 * stores, the icache is cleaned by libsystem_platform, and the window is a few instructions long. */

static kern_return_t
trap_vm_protect(mach_port_t task, uintptr_t addr, uintptr_t size, int prot)
{
	register uintptr_t x0 __asm__("x0") = task;
	register uintptr_t x1 __asm__("x1") = addr;
	register uintptr_t x2 __asm__("x2") = size;
	register uintptr_t x3 __asm__("x3") = 0;
	register uintptr_t x4 __asm__("x4") = (uintptr_t)prot;
	register intptr_t x16 __asm__("x16") = -14;
	__asm__ volatile("svc #0x80" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x16) : "memory", "cc");
	return (kern_return_t)x0;
}

static int
patch_cerror(void)
{
	static const uint32_t cerror_words[4] = { 0xa9be4ff4, 0xa9017bfd, 0x910043fd, 0xaa0003f3 };
	static const uint32_t nocancel_words[4] = { 0x901032a8, 0xb90cc100, 0xd53bd068, 0xf9400508 };
	volatile uint32_t *c1 = (volatile uint32_t *)dlsym(RTLD_DEFAULT, "cerror");
	volatile uint32_t *c2 = (volatile uint32_t *)dlsym(RTLD_DEFAULT, "cerror_nocancel");
	if (c1 == NULL || c2 == NULL || memcmp((const void *)c1, cerror_words, 16) != 0 ||
	    memcmp((const void *)c2, nocancel_words, 16) != 0) {
		os_log(OS_LOG_DEFAULT, "UMI trace: cerror not as expected: left alone");
		return 0;
	}
	uintptr_t page = (uintptr_t)c1 & ~(uintptr_t)(vm_page_size - 1);
	if (((uintptr_t)c2 & ~(uintptr_t)(vm_page_size - 1)) != page ||
	    ((uintptr_t)c1 + 16 - page) > vm_page_size || ((uintptr_t)c2 + 16 - page) > vm_page_size) {
		os_log(OS_LOG_DEFAULT, "UMI trace: cerror entries not in one page: left alone");
		return 0;
	}
	uint32_t p1[4] = { 0x58000051, 0xd61f0220, 0, 0 };   /* ldr x17, #8; br x17; .quad target */
	uint32_t p2[4] = { 0x58000051, 0xd61f0220, 0, 0 };
	uintptr_t t1 = (uintptr_t)umi_cerror_entry, t2 = (uintptr_t)umi_cerror_nocancel_entry;
	p1[2] = (uint32_t)t1; p1[3] = (uint32_t)(t1 >> 32);
	p2[2] = (uint32_t)t2; p2[3] = (uint32_t)(t2 >> 32);
	mach_port_t task = mach_task_self();
	void (*flush)(void *, size_t) = sys_icache_invalidate;
	/* --- the page is not executable from here ... */
	kern_return_t kr = trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
	if (kr != KERN_SUCCESS) {
		os_log(OS_LOG_DEFAULT, "UMI trace: cerror page not writable (%d)", kr);
		return 0;
	}
	for (int i = 0; i < 4; i++) {
		c2[i] = p2[i];
		c1[i] = p1[i];
	}
	flush((void *)page, vm_page_size);
	kr = trap_vm_protect(task, page, vm_page_size, VM_PROT_READ | VM_PROT_EXECUTE);
	/* ... to here --- */
	if (kr != KERN_SUCCESS) {
		_exit(1);
	}
	return 1;
}

/* ---- crashes: a task exception port, served by its own thread ----
 * A signal handler cannot run when the faulting thread has overflowed its stack (the kernel then turns
 * the SIGBUS into SIGILL, which is what fileproviderd showed), so the exception is taken at the Mach
 * level instead: the crashed thread's registers and frame chain are logged, then KERN_FAILURE is
 * answered so the kernel goes on to the host handler and the usual signal. */

#include <mach/exception_types.h>
#include <mach/ndr.h>
#include <mach/thread_status.h>

static mach_port_t exc_port;

static int
peek(uintptr_t a, void *out, size_t n)
{
	vm_size_t got = 0;
	return vm_read_overwrite(mach_task_self(), (vm_address_t)a, n, (vm_address_t)out, &got) == KERN_SUCCESS && got == n;
}

static void *
exception_thread(void *arg)
{
	(void)arg;
	for (unsigned served = 0;; served++) {
		struct {
			mach_msg_header_t head;
			mach_msg_body_t body;
			mach_msg_port_descriptor_t thread, task;
			NDR_record_t ndr;
			exception_type_t exception;
			mach_msg_type_number_t code_count;
			int64_t code[2];
			char trailer[512];
		} req;
		memset(&req, 0, sizeof(req));
		if (mach_msg(&req.head, MACH_RCV_MSG | MACH_RCV_LARGE, 0, sizeof(req), exc_port, MACH_MSG_TIMEOUT_NONE,
		    MACH_PORT_NULL) != MACH_MSG_SUCCESS) {
			continue;
		}
		mach_port_t thread = req.thread.name;
		arm_thread_state64_t ts;
		arm_exception_state64_t es;
		mach_msg_type_number_t n1 = ARM_THREAD_STATE64_COUNT, n2 = ARM_EXCEPTION_STATE64_COUNT;
		memset(&ts, 0, sizeof(ts));
		memset(&es, 0, sizeof(es));
		thread_get_state(thread, ARM_THREAD_STATE64, (thread_state_t)&ts, &n1);
		thread_get_state(thread, ARM_EXCEPTION_STATE64, (thread_state_t)&es, &n2);
		if (served < 6) {
			char bt[24][96];
			where((uintptr_t)ts.__pc, bt[0], sizeof(bt[0]));
			where((uintptr_t)ts.__lr, bt[1], sizeof(bt[1]));
			unsigned n = 2;
			uintptr_t fp = (uintptr_t)ts.__fp;
			for (; n < 24 && fp != 0 && (fp & 7) == 0; n++) {
				uintptr_t rec[2];
				if (!peek(fp, rec, sizeof(rec))) {
					break;
				}
				where(rec[1], bt[n], sizeof(bt[n]));
				fp = rec[0];
			}
			for (unsigned i = n; i < 24; i++) {
				bt[i][0] = 0;
			}
			os_log_fault(OS_LOG_DEFAULT, "UMI trace: exception %d codes %#llx %#llx far %#llx esr %#x sp %#llx fp %#llx depth>=%u",
			    req.exception, (unsigned long long)req.code[0], (unsigned long long)req.code[1],
			    (unsigned long long)es.__far, es.__esr, (unsigned long long)ts.__sp, (unsigned long long)ts.__fp, n);
			for (unsigned i = 0; i < 24; i += 6) {
				os_log_fault(OS_LOG_DEFAULT, "UMI trace: bt[%u..] %{public}s < %{public}s < %{public}s < %{public}s < %{public}s < %{public}s",
				    i, bt[i], bt[i + 1], bt[i + 2], bt[i + 3], bt[i + 4], bt[i + 5]);
			}
			/* deeper part of the chain, for recursion: frames 200.. */
			for (unsigned skip = 24; skip < 200 && fp != 0 && (fp & 7) == 0; skip++) {
				uintptr_t rec[2];
				if (!peek(fp, rec, sizeof(rec))) {
					fp = 0;
					break;
				}
				fp = rec[0];
			}
			if (fp != 0) {
				char deep[6][96];
				unsigned k = 0;
				for (; k < 6 && fp != 0 && (fp & 7) == 0; k++) {
					uintptr_t rec[2];
					if (!peek(fp, rec, sizeof(rec))) {
						break;
					}
					where(rec[1], deep[k], sizeof(deep[k]));
					fp = rec[0];
				}
				for (unsigned i = k; i < 6; i++) {
					deep[i][0] = 0;
				}
				os_log_fault(OS_LOG_DEFAULT, "UMI trace: bt[200..] %{public}s < %{public}s < %{public}s < %{public}s < %{public}s < %{public}s",
				    deep[0], deep[1], deep[2], deep[3], deep[4], deep[5]);
			}
			usleep(300000);
		}
		struct {
			mach_msg_header_t head;
			NDR_record_t ndr;
			kern_return_t ret;
		} rep;
		memset(&rep, 0, sizeof(rep));
		rep.head.msgh_bits = MACH_MSGH_BITS(MACH_MSGH_BITS_REMOTE(req.head.msgh_bits), 0);
		rep.head.msgh_size = sizeof(rep);
		rep.head.msgh_remote_port = req.head.msgh_remote_port;
		rep.head.msgh_id = req.head.msgh_id + 100;
		rep.ndr = NDR_record;
		rep.ret = KERN_FAILURE;
		mach_msg(&rep.head, MACH_SEND_MSG, sizeof(rep), 0, MACH_PORT_NULL, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
		mach_port_deallocate(mach_task_self(), thread);
		mach_port_deallocate(mach_task_self(), req.task.name);
	}
	return NULL;
}

static void
catch_faults(void)
{
	mach_port_t self = mach_task_self();
	if (mach_port_allocate(self, MACH_PORT_RIGHT_RECEIVE, &exc_port) != KERN_SUCCESS ||
	    mach_port_insert_right(self, exc_port, exc_port, MACH_MSG_TYPE_MAKE_SEND) != KERN_SUCCESS) {
		return;
	}
	pthread_t t;
	if (pthread_create(&t, NULL, exception_thread, NULL) != 0) {
		return;
	}
	pthread_detach(t);
	kern_return_t kr = task_set_exception_ports(self, EXC_MASK_BAD_ACCESS | EXC_MASK_BAD_INSTRUCTION |
	    EXC_MASK_ARITHMETIC | EXC_MASK_BREAKPOINT | EXC_MASK_GUARD, exc_port,
	    (exception_behavior_t)(EXCEPTION_DEFAULT | MACH_EXCEPTION_CODES), THREAD_STATE_NONE);
	os_log(OS_LOG_DEFAULT, "UMI trace: exception port in %{public}s: %d", getprogname(), kr);
}

__attribute__((constructor(200)))
static void
umi_trace_init(void)
{
	const char *name = getprogname();
	size_t length = 0;
	const void *cache = _dyld_get_shared_cache_range(&length);
	if (cache == NULL || name == NULL || getenv("UMI_FILEPROVIDER_OFF") != NULL) {
		return;
	}
	int extension = strcmp(name, "LocalStorageFileProvider") == 0;
	if (!extension && strcmp(name, "fileproviderd") != 0) {
		return;
	}
	cache_slide = (uintptr_t)cache - 0x180000000UL;
	if (extension) {
		for (uint32_t i = 0; i < _dyld_image_count(); i++) {
			const char *p = _dyld_get_image_name(i);
			const char *b = p ? strrchr(p, '/') : NULL;
			if (b != NULL && strcmp(b, "/LocalStorageFileProvider") == 0) {
				const struct mach_header_64 *mh = (const struct mach_header_64 *)_dyld_get_image_header(i);
				exe_slide = (uintptr_t)_dyld_get_image_vmaddr_slide(i);
				exe_lo = (uintptr_t)mh;
				exe_hi = exe_lo + 0x900000;
				tracing = 1;
			}
		}
	}
	catch_faults();
	if (tracing) {
		os_log(OS_LOG_DEFAULT, "UMI trace: extension at %#lx (slide %#lx)", (unsigned long)exe_lo, (unsigned long)exe_slide);
	}
	install_unredact();
	if (!tracing) {
		return;
	}
	kernel_errno = (int *)dlsym(RTLD_DEFAULT, "errno");
	unsigned wrapped = 0;
	for (unsigned i = 0; i < TRACE_COUNT; i++) {
		uintptr_t *slot = (uintptr_t *)(trace_table[i].slot + exe_slide);
		void *fn = dlsym(RTLD_DEFAULT, trace_table[i].name);
		if (fn == NULL || *slot != (uintptr_t)fn) {
			os_log(OS_LOG_DEFAULT, "UMI trace: slot of %{public}s holds %#lx, not %p", trace_table[i].name,
			    (unsigned long)*slot, fn);
			continue;
		}
		real_fn[i] = fn;
		wrapped += set_slot(slot, (uintptr_t)fn, umi_thunks[i]);
	}
	int patched = patch_cerror();
	os_log(OS_LOG_DEFAULT, "UMI trace: %u/%u extension imports wrapped, cerror %d, exe slide %#lx",
	    wrapped, TRACE_COUNT, patched, (unsigned long)exe_slide);
}
/*
 * Aligns Settings storage capacity reporting with /private/var (/dev/ufs_data):
 * - STStorageDiskMonitor (iPhone Storage) normally queries "/" (read-only system.apfs ~2.89 GB).
 * - PSGAboutDataSource (General -> About) formats "User Data Capacity" and "User Data Available".
 * Redirect both to /private/var metrics so Settings and MobileGestalt DiskUsage agree.
 */
#import <Foundation/Foundation.h>
#include <math.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/attr.h>
#include <unistd.h>

static IMP orig_disk_init;
static IMP orig_update_disk_space;
static IMP orig_about_set_value;
static bool storage_hooks_installed;
static bool about_hooks_installed;

struct vol_size_attrbuf {
	uint32_t length;
	off_t total;
	off_t avail;
} __attribute__((packed));

static bool
umi_var_disk_metrics(uint64_t *total_out, uint64_t *avail_out)
{
	struct attrlist alist;
	struct vol_size_attrbuf abuf;

	memset(&alist, 0, sizeof(alist));
	alist.bitmapcount = ATTR_BIT_MAP_COUNT;
	alist.volattr = ATTR_VOL_INFO | ATTR_VOL_SIZE | ATTR_VOL_SPACEFREE;
	memset(&abuf, 0, sizeof(abuf));
	if (getattrlist("/private/var", &alist, &abuf, sizeof(abuf), 0) != 0 ||
	    abuf.total <= 0 || abuf.avail < 0) {
		return false;
	}
	*total_out = (uint64_t)abuf.total;
	*avail_out = (uint64_t)abuf.avail;
	return true;
}

static long long umi_rounded_gb_bytes(uint64_t total_bytes)
{
	return llround((double)total_bytes / 1000000000.0) * 1000000000LL;
}

static id umi_make_storage_space(id monitor, uint64_t total_bytes, uint64_t free_bytes, long long purge_bytes)
{
	Class mon_cls = [monitor class];
	Ivar dev_ivar = class_getInstanceVariable(mon_cls, "_deviceSize");
	if (dev_ivar) {
		long long rounded = umi_rounded_gb_bytes(total_bytes);
		*(long long *)((char *)(__bridge void *)monitor + ivar_getOffset(dev_ivar)) = rounded;
	}
	Class space_cls = NSClassFromString(@"STStorageSpace");
	SEL init_sel = sel_registerName("initWithTotal:free:purgeable:");
	if (!space_cls || ![space_cls instancesRespondToSelector:init_sel]) {
		return nil;
	}
	id alloced = ((id (*)(Class, SEL))objc_msgSend)(space_cls, @selector(alloc));
	id space = ((id (*)(id, SEL, long long, long long, long long))objc_msgSend)(
	    alloced, init_sel, (long long)total_bytes, (long long)free_bytes, purge_bytes);
	if (!space) {
		return nil;
	}
	[monitor setValue:space forKey:@"storageSpace"];
	return space;
}

static long long
umi_read_purgeable_bytes(id space)
{
	if (!space) {
		return 0;
	}
	Ivar purge_ivar = class_getInstanceVariable([space class], "_purgeableBytes");
	if (purge_ivar) {
		long long val = *(long long *)((char *)(__bridge void *)space + ivar_getOffset(purge_ivar));
		if (val >= 0) {
			return val;
		}
	}
	SEL purge_sel = sel_registerName("purgeableBytes");
	if ([space respondsToSelector:purge_sel]) {
		return ((long long (*)(id, SEL))objc_msgSend)(space, purge_sel);
	}
	return 0;
}

static void
umi_disk_monitor_update_space(id self, SEL _cmd)
{
	((void (*)(id, SEL))orig_update_disk_space)(self, _cmd);
	uint64_t total_bytes = 0, free_bytes = 0;
	if (!umi_var_disk_metrics(&total_bytes, &free_bytes)) {
		return;
	}
	Ivar space_ivar = class_getInstanceVariable([self class], "_storageSpace");
	id orig = space_ivar ? object_getIvar(self, space_ivar) : nil;
	long long purge_bytes = umi_read_purgeable_bytes(orig);
	id aligned = umi_make_storage_space(self, total_bytes, free_bytes, purge_bytes);
	NSLog(@"UMI storage: updateDiskSpace orig=%@ aligned=%@ total=%llu free=%llu purge=%lld",
	    orig, aligned, (unsigned long long)total_bytes, (unsigned long long)free_bytes, purge_bytes);
}

static id umi_disk_monitor_init(id self, SEL _cmd)
{
	self = ((id (*)(id, SEL))orig_disk_init)(self, _cmd);
	if (!self) {
		return nil;
	}
	uint64_t total_bytes = 0, free_bytes = 0;
	if (umi_var_disk_metrics(&total_bytes, &free_bytes)) {
		Ivar dev_ivar = class_getInstanceVariable([self class], "_deviceSize");
		if (dev_ivar) {
			*(long long *)((char *)(__bridge void *)self + ivar_getOffset(dev_ivar)) =
			    umi_rounded_gb_bytes(total_bytes);
		}
	}
	return self;
}

static void umi_about_set_value(id self, SEL _cmd, id value, id key)
{
	if ([key isKindOfClass:[NSString class]]) {
		if ([key isEqualToString:@"User Data Capacity"]) {
			uint64_t total_bytes = 0, free_bytes = 0;
			if (umi_var_disk_metrics(&total_bytes, &free_bytes)) {
				long long rounded = umi_rounded_gb_bytes(total_bytes);
				NSString *aligned = [NSByteCountFormatter stringFromByteCount:rounded
				                                                   countStyle:NSByteCountFormatterCountStyleDecimal];
				NSLog(@"UMI storage: About %@ orig=%@ aligned=%@ (raw=%llu)",
				    key, value, aligned, (unsigned long long)total_bytes);
				value = aligned;
			}
		} else if ([key isEqualToString:@"User Data Available"]) {
			NSLog(@"UMI storage: About %@ val=%@", key, value);
		}
	}
	((void (*)(id, SEL, id, id))orig_about_set_value)(self, _cmd, value, key);
}

static void
try_install_storage_hooks(void)
{
	if (!storage_hooks_installed) {
		Class mon = NSClassFromString(@"STStorageDiskMonitor");
		if (mon) {
			Method m_upd = class_getInstanceMethod(mon, sel_registerName("updateDiskSpace"));
			Method m_init = class_getInstanceMethod(mon, @selector(init));
			if (m_upd && m_init) {
				orig_update_disk_space = method_setImplementation(m_upd, (IMP)umi_disk_monitor_update_space);
				orig_disk_init = method_setImplementation(m_init, (IMP)umi_disk_monitor_init);
				storage_hooks_installed = true;
				NSLog(@"UMI storage: installed STStorageDiskMonitor hooks");
			}
		}
	}
	if (!about_hooks_installed) {
		Class about = NSClassFromString(@"PSGAboutDataSource");
		if (about) {
			Method m_set = class_getInstanceMethod(about, sel_registerName("_setValue:forSpecifierWithKey:"));
			if (m_set) {
				orig_about_set_value = method_setImplementation(m_set, (IMP)umi_about_set_value);
				about_hooks_installed = true;
				NSLog(@"UMI storage: installed PSGAboutDataSource hook");
			}
		}
	}
}

__attribute__((constructor)) static void
start_storage_settings(void)
{
	if (strcmp(getprogname(), "Preferences") != 0) {
		return;
	}
	dispatch_async(dispatch_get_main_queue(), ^{
		try_install_storage_hooks();
		[[NSNotificationCenter defaultCenter]
		    addObserverForName:NSBundleDidLoadNotification
		                object:nil
		                 queue:[NSOperationQueue mainQueue]
		            usingBlock:^(__unused NSNotification *note) {
			            try_install_storage_hooks();
		            }];
	});
}

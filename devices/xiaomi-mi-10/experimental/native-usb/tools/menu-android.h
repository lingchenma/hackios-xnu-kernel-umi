/* Stock ABL prepares the Linux Image, initramfs and device tree. The prefix
 * saves that tree in the UMI firmware's reserved Kernel region before UEFI.
 * All addresses and hashes below belong to the supported stock boot image. */
#include "stock-facts.h"

/* Public QcomPkg EFIScm.h protocol prefix through ScmExitBootServicesHandler. */
struct umi_scm_boot_protocol {
    uint64_t revision;
    void *sys_call, *fast_call_2, *get_version, *register_callback, *send_command;
    efi_status (EFIAPI *exit_boot_services)(struct umi_scm_boot_protocol *self);
};
_Static_assert(__builtin_offsetof(struct umi_scm_boot_protocol, exit_boot_services) == 48,
    "unexpected Qualcomm SCM protocol layout");

static const char *
umi_boot_stock_android(void)
{
    const uint64_t *record = (const uint64_t *)(uintptr_t)0xa9200000;
    if (record[0] != 0x314c42414d494d55ULL || record[2] != 0xa9000000 ||
        record[3] < 40 || record[3] > 0x200000 || record[1] < 0xa0000000 ||
        record[1] > 0xa9000000 - STOCK_KERNEL_MEMORY) return "invalid boot record";
    uint64_t kernel = record[1], size = record[3];
    uint8_t *tree = (uint8_t *)(uintptr_t)record[2];
    uint8_t digest[32];
    if (memcmp(tree, "\xd0\x0d\xfe\xed", 4) ||
        __builtin_bswap32(*(uint32_t *)(tree + 4)) != size) return "invalid Android device tree";
    sha256((void *)(uintptr_t)kernel, STOCK_KERNEL_BYTES, digest);
    if (memcmp(digest, stock_kernel_hash, sizeof(digest))) return "Linux Image checksum";
    /* The ABL initrd is inside the UMI firmware's reserved Kernel region.
     * Only accept this build's measured address, size, and original contents. */
    sha256((void *)(uintptr_t)STOCK_INITRD_AT, STOCK_INITRD_BYTES, digest);
    if (memcmp(digest, stock_initrd_hash, sizeof(digest))) return "initramfs checksum";

    static const char pending[] = "umi_menu_entry=pending";
    uint8_t *marker = NULL;
    for (unsigned i = 0; i + sizeof(pending) <= size; ++i) {
        if (tree[i] == 'u' && !memcmp(tree + i, pending, sizeof(pending) - 1) &&
            (!tree[i + sizeof(pending) - 1] || tree[i + sizeof(pending) - 1] == ' ')) {
            if (marker) return "duplicate menu marker";
            marker = tree + i;
        }
    }
    if (!marker || READ_SYSREG(CurrentEL) != 4) return "missing menu marker or wrong exception level";
    flush_dcache(kernel, kernel + STOCK_KERNEL_MEMORY);
    flush_dcache(STOCK_INITRD_AT, STOCK_INITRD_AT + STOCK_INITRD_BYTES);
    static const efi_guid scm_guid = {0x77ed108d, 0x8524, 0x4b8b,
        {0x9d, 0x2e, 0x34, 0x98, 0x7a, 0xec, 0xb9, 0xc1}};
    struct umi_scm_boot_protocol *scm = NULL;
    if (EFI_ERROR(BS->locate_protocol(&scm_guid, NULL, (void **)&scm)) ||
        !scm || !scm->exit_boot_services) return "Qualcomm boot services unavailable";
    if (USB && !umi_usb_park()) return "USB controller still active";
    if (EFI_ERROR(scm->exit_boot_services(scm))) return "Qualcomm boot services handoff";

    static uint8_t map[65536] __attribute__((aligned(8)));
    uint64_t key, descriptor_size;
    uint32_t version;
    for (unsigned retry = 0; retry < 2; ++retry) {
        uint64_t bytes = sizeof(map);
        if (EFI_ERROR(BS->get_memory_map(&bytes, map, &key, &descriptor_size, &version))) {
            if (!retry) return "UEFI memory map";
            break;
        }
        memcpy(marker, "umi_menu_entry=android", sizeof(pending) - 1);
        flush_dcache((uintptr_t)tree, (uintptr_t)tree + size);
        efi_status status = BS->exit_boot_services(IMAGE, key);
        if (!EFI_ERROR(status)) {
            /* The UMI firmware uses identity mappings. No stack or boot-service
             * calls after changing SCTLR. x0..x3 follow the Linux arm64 ABI. */
            __asm__ volatile(
                "mov x9, %0\nmov x10, %1\nmsr daifset, #15\ndsb sy\n"
                "mrs x11, sctlr_el1\nbic x11, x11, #1\nbic x11, x11, #4\n"
                "bic x11, x11, #0x1000\nmsr sctlr_el1, x11\nisb\n"
                "ic iallu\ndsb sy\nisb\nmov x0, x10\nmov x1, xzr\n"
                "mov x2, xzr\nmov x3, xzr\nbr x9"
                : : "r"(kernel), "r"(tree) : "x0","x1","x2","x3","x9","x10","x11","memory");
            __builtin_unreachable();
        }
        if (status != (EFI_ERROR_BIT | 2)) break;
    }
    /* Boot services may be partially shut down after an unsuccessful exit. */
    ST->rt->reset_system(0, 0, 0, NULL);
    for (;;) __asm__ volatile("wfi");
}

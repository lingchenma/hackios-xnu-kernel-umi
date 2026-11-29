/* Only the existing boot chooser record is writable here. The iOS root
 * block device stays read-only, including while selecting Android. */
_Static_assert(FB_BLOCK == DISK_BYTES_PER_BLOCK, "menu state uses one UFS block");
_Static_assert(FB_STATE_BLOCK < UMI_DARWIN_VOLUME_FIRST, "boot state must precede the data volume");

static uint8_t menu_state_block[FB_BLOCK] __attribute__((aligned(4096)));

static int
umi_read_menu_preference(void)
{
    if (!disk_lun || EFI_ERROR(disk_lun->read_blocks(disk_lun, disk_lun->media->media_id,
        DISK_FIRST + FB_STATE_BLOCK, FB_BLOCK, menu_state_block))) return -1;
    struct fb_state state;
    memcpy(&state, menu_state_block, sizeof(state));
    if (fb_state_sound(&state)) return (state.flags & FB_LAST_ANDROID) ? 0 : 1;
    for (unsigned i = 0; i < FB_BLOCK; i++)
        if (menu_state_block[i]) return -1;
    return 2; /* Empty reserved block: default to Android until a choice has been made. */
}

static int
umi_default_ios(void)
{
    run_ufs_gpt_survey();
    return disk_find() && umi_read_menu_preference() == 1;
}

static int
umi_save_menu_preference(int ios)
{
    int last = umi_read_menu_preference();
    if (last == ios) return 1;
    if (last < 0 || disk_lun->media->read_only || !disk_lun->write_blocks ||
        !disk_lun->flush_blocks) return 0;
    struct fb_state state;
    memcpy(&state, menu_state_block, sizeof(state));
    memcpy(state.magic, fb_state_magic, sizeof(state.magic));
    if (ios) state.flags &= ~FB_LAST_ANDROID;
    else state.flags |= FB_LAST_ANDROID;
    state.sum = fb_fnv((const uint8_t *)&state, __builtin_offsetof(struct fb_state, sum),
        0xcbf29ce484222325ULL);
    memcpy(menu_state_block, &state, sizeof(state));
    const uint64_t lba = DISK_FIRST + FB_STATE_BLOCK;
    uint32_t id = disk_lun->media->media_id;
    return !EFI_ERROR(disk_lun->write_blocks(disk_lun, id, lba, FB_BLOCK, menu_state_block)) &&
        !EFI_ERROR(disk_lun->flush_blocks(disk_lun)) &&
        !EFI_ERROR(disk_lun->read_blocks(disk_lun, id, lba, FB_BLOCK, ufs_buffer)) &&
        !memcmp(ufs_buffer, menu_state_block, FB_BLOCK);
}

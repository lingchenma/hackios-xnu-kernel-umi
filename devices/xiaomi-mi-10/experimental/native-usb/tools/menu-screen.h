/* Each generated word holds a repeat count and an RGB565 pixel. The Mi 10
 * GOP uses 32-bit BGRX pixels and may have padding at the end of each row. */
#include "umi-menu-art.h"

static void
umi_draw_os_picker(int ios)
{
    const uint32_t *runs = ios ? umi_menu_ios_runs : umi_menu_android_runs;
    size_t nr = (ios ? sizeof(umi_menu_ios_runs) : sizeof(umi_menu_android_runs)) / sizeof(*runs);
    if (!SCREEN.base || SCREEN.width != 1080 || SCREEN.height != 2340 ||
        SCREEN.stride < SCREEN.width * 4 || SCREEN.stride % 4) return;
    unsigned x = 0, y = 0;
    size_t pitch = SCREEN.stride / sizeof(uint32_t);
    uint32_t *row = (uint32_t *)(uintptr_t)SCREEN.base;
    for (size_t i = 0; i < nr; ++i) {
        unsigned run = runs[i] >> 16;
        uint32_t r = (runs[i] >> 11) & 31, g = (runs[i] >> 5) & 63, b = runs[i] & 31;
        uint32_t pixel = ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
        while (run--) {
            if (y >= SCREEN.height) return;
            row[x] = row[x + 1] = row[pitch + x] = row[pitch + x + 1] = pixel;
            x += 2;
            if (x == SCREEN.width) {
                row += 2 * pitch;
                x = 0;
                y += 2;
            }
        }
    }
    clean_dcache(SCREEN.base, SCREEN.base + (uint64_t)SCREEN.stride * SCREEN.height);
}

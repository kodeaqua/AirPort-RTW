// SPDX-License-Identifier: GPL-2.0
// Host test for scan_add_frame(). Build and run: make test-8192ee
#undef NDEBUG
#include "rtl8192ee_scan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main()
{
    static scan_result r;
    uint8_t f[45] = {0x80};
    memset(f + 16, 0xAB, 6);
    const uint8_t ies[] = {0, 3, 'f', 'o', 'o', 3, 1, 11};
    memcpy(f + 36, ies, sizeof ies);
    assert(scan_add_frame(&r, f, 44, -70) && scan_add_frame(&r, f, 44, -50) && scan_add_frame(&r, f, 44, -60));
    assert(r.n_aps == 1 && r.ap[0].frames == 3 && r.ap[0].signal == -50 && r.ap[0].channel == 11);
    assert(!strcmp(r.ap[0].ssid, "foo"));
    f[0] = 0x08; assert(!scan_add_frame(&r, f, 44, 0));     // data frame

    // Random frames in exact-size heap buffers: ASan catches any over-read.
    srand(1);
    for (int i = 0; i < 200000; i++) {
        const uint32_t n = rand() % 120;
        uint8_t *b = (uint8_t *)malloc(n ? n : 1);
        for (uint32_t k = 0; k < n; k++) b[k] = rand();
        if (n) b[0] = 0x80;
        scan_add_frame(&r, b, n, -40);
        free(b);
    }
    assert(r.n_aps == kScanMaxAps);
    puts("beacon parse OK");
}

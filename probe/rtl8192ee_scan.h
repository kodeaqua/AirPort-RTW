/* SPDX-License-Identifier: GPL-2.0 */
/* Passive-scan self test: result layout and the (pure, host-tested) beacon parser. */
#pragma once
#include <stdint.h>
#include <string.h>

enum { kScanChannels = 13, kScanMaxAps = 32 };

struct scan_ap { uint8_t bssid[6], channel; int8_t signal; uint32_t frames; uint8_t ssid_len; char ssid[33]; };
struct scan_result {
    int probe_ret, start_ret, addif_ret;
    uint32_t fw_version, mcufwdl, cr, rcr, rx_idx;
    uint32_t frames, beacons, channel_frames[kScanChannels];
    uint32_t n_aps;
    struct scan_ap ap[kScanMaxAps];
};

/* Record a beacon or probe response (802.11 header first, FCS removed). Returns 1 if it was one. */
static inline int scan_add_frame(struct scan_result *r, const uint8_t *f, uint32_t len, int8_t signal)
{
    if (len < 36 || (f[0] != 0x80 && f[0] != 0x50)) return 0;
    r->beacons++;
    struct scan_ap *ap = 0;
    for (uint32_t i = 0; i < r->n_aps; i++)
        if (!memcmp(r->ap[i].bssid, f + 16, 6)) ap = &r->ap[i];
    if (!ap) {
        if (r->n_aps == kScanMaxAps) return 1;
        ap = &r->ap[r->n_aps++];
        memset(ap, 0, sizeof *ap);
        memcpy(ap->bssid, f + 16, 6);
        ap->signal = signal;
    }
    ap->frames++;
    if (signal > ap->signal) ap->signal = signal;
    for (uint32_t p = 36; p + 2 <= len && p + 2 + f[p + 1] <= len; p += 2 + f[p + 1]) {
        const uint8_t n = f[p + 1], *d = f + p + 2;
        if (f[p] == 0 && n && n <= 32) { memcpy(ap->ssid, d, n); ap->ssid[n] = 0; ap->ssid_len = n; }
        if (f[p] == 3 && n == 1) ap->channel = d[0];
    }
    return 1;
}

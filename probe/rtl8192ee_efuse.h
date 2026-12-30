/* SPDX-License-Identifier: GPL-2.0 */
/* RTL8192EE efuse decode, ported from Linux v6.12 rtlwifi/efuse.c read_efuse().
 * Pure logic: `rd(addr, &byte)` returns false on a hardware timeout. */
#pragma once
#include <stdint.h>
#include <string.h>

enum {
    kEfuseMapSize = 512,    /* HWSET_MAX_SIZE */
    kEfuseSections = 64,    /* EFUSE_MAX_SECTION */
    kEfuseRealLen = 256,    /* EFUSE_REAL_CONTENT_LEN */
    kEepromId = 0x8129,     /* RTL8192E_EEPROM_ID */
    kEepromMac = 0xD0, kEepromVid = 0xD6, kEepromDid = 0xD8,
};

template <typename Read>
static bool rtl8192ee_efuse_decode(Read rd, uint8_t map[kEfuseMapSize])
{
    memset(map, 0xFF, kEfuseMapSize);
    uint16_t addr = 0;
    while (addr < kEfuseRealLen) {
        uint8_t hdr, offset, wren;
        if (!rd(addr++, &hdr)) return false;
        if (hdr == 0xFF) break;
        if ((hdr & 0x1F) == 0x0F) {             /* extended header */
            uint8_t ext;
            if (addr >= kEfuseRealLen) break;
            if (!rd(addr++, &ext)) return false;
            if ((ext & 0x0F) == 0x0F) continue; /* no words enabled */
            offset = ((ext & 0xF0) >> 1) | (hdr >> 5);
            wren = ext & 0x0F;
        } else {
            offset = hdr >> 4;
            wren = hdr & 0x0F;
        }
        if (offset >= kEfuseSections) continue; /* same as Linux: data not skipped */
        for (int w = 0; w < 4; w++, wren >>= 1) {
            if (wren & 1) continue;
            for (int b = 0; b < 2; b++) {
                if (addr >= kEfuseRealLen) return true;
                if (!rd(addr++, &map[offset * 8 + w * 2 + b])) return false;
            }
        }
    }
    return true;
}

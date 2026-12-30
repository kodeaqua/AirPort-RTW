// SPDX-License-Identifier: GPL-2.0
// Host test for rtl8192ee_efuse.h. Build and run: make test-8192ee
#undef NDEBUG
#include "rtl8192ee_efuse.h"
#include <assert.h>
#include <stdio.h>

int main()
{
    uint8_t raw[kEfuseRealLen], map[kEfuseMapSize];
    memset(raw, 0xFF, sizeof raw);
    const uint8_t data[] = {
        0x0E, 0x29, 0x81,                       // section 0, word 0: EEPROM ID
        0x4F, 0x30, 1, 2, 3, 4, 5, 6, 0xEC, 0x10, // section 26 (0xD0), all words: MAC + VID
    };
    memcpy(raw, data, sizeof data);
    int maxAddr = -1;
    auto rd = [&](uint16_t a, uint8_t *v) { assert(a < sizeof raw); if (a > maxAddr) maxAddr = a; *v = raw[a]; return true; };
    assert(rtl8192ee_efuse_decode(rd, map));
    assert((map[0] | map[1] << 8) == kEepromId && map[2] == 0xFF);
    for (int i = 0; i < 6; i++) assert(map[kEepromMac + i] == i + 1);
    assert(map[kEepromVid] == 0xEC && map[kEepromVid + 1] == 0x10);
    assert(maxAddr == (int)sizeof data);        // stops at the 0xFF terminator

    // Every possible fill byte: must stay in bounds and terminate.
    for (int f = 0; f < 256; f++) { memset(raw, f, sizeof raw); assert(rtl8192ee_efuse_decode(rd, map)); }
    assert(!rtl8192ee_efuse_decode([](uint16_t, uint8_t *) { return false; }, map));
    puts("efuse decode OK");
}

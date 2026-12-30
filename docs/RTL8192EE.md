# RTL8192EE (10ec:818b) bring-up

Core: Linux v6.17 `rtlwifi/rtl8192ee`, compiled against `src/compat` plus `src/rtlwifi/compat/rtlwifi_compat.h`.
2.4 GHz only, 2T2R 802.11n.

| Stage | State |
|---|---|
| 1. Probe kext: chip ID, efuse, MAC (`make probe-8192ee`) | passed on hardware 2026-12-30 (ID `818B10EC`, EEPROM `8129`, SYS_CFG1 `0D441138`) |
| 2. Core compiles, no missing or duplicate symbols (`make rtl8192ee-core`) | done |
| 3. Power on, firmware, radio init, passive scan (`sudo build/out/rtlscan`, then `ioreg -r -c RTL8192EEProbe -l`) | passed on hardware 2026-12-30 (firmware 35.7, MCUFWDL `000706C6`, 16 beacons from 4 BSSIDs, no DMA leak) |
| 4. Frontend hookup (core-ops dispatch), WPA2 join (`make airport`) | WPA2 join, DHCP and traffic passed on hardware 2026-12-30 (45 Mbit/s down, 47 up, HT20, macOS 26.7.5) |
| 5. Wi-Fi off/on, sleep/wake | passed on hardware 2026-12-30 (one-minute sleep, auto-join about 2 s after wake) |

Setup: `scripts/bootstrap-deps.sh`, then `scripts/fetch-rtlwifi.sh`.

Things that compile but bite at runtime:
- `dma_unmap_single` must copy the bounce buffer back for RX. The rtlwifi shim does; plain rtw88 shim does not.
- PCI config accessors truncate offsets to 8 bits. rtlwifi writes 0x719, which would land in BAR2; the shim drops it.
- `rtl_core_module_init` must run before probe. `rtl8192ee_core_probe` calls it.
- `rtw88_*` helpers in `rtw88_compat.c` cast to `rtw_dev`. Every one must check `g_rtw88_core_ops` first
  (`tests/check_core_ops_dispatch.py`); the RTL8192EE side is `src/rtlwifi/rtl8192ee_core_ops.c`.
- rtlwifi's `FIF_ALLMULTI` off also stops broadcast (ARP, DHCP). The glue never passes it on.
- RX descriptors include CRC-error frames (`RCR_ACRC32`), so the ring advances more than the frame count.
- Upstream counts received buffers with `calc_fifo_space()`, one too few, so the newest frame waited for the next
  interrupt (gateway ping averaged 50 ms). Fixed by `patches/rtlwifi/0003`; 2 ms on hardware afterwards.
- btcoexist is not built (`patches/rtlwifi/0001`).

Throughput on hardware varies between runs: 13-49 Mbit/s down, 27-58 up, with brief stalls (one download, two uploads) of unknown cause.
Ruled out for the slow runs: CPU load, AWDL channel hops (`awdl_hops_performed=0`), weak signal (about -20 dBm) and a
Wi-Fi off/on. `RX_REORDER_LATE_DROPS` rises with almost no skipped frames, which points to retransmissions on a busy
channel; this was not confirmed with a capture.

Probe results: `ioreg -r -c RTL8192EEProbe -l`. Do not load the probe together with a driver for the same card.

# AirPort-RTW 1.4.0

This update adds native support for the **Realtek RTL8192EE** PCIe card (`10ec:818b`, 2.4 GHz, 802.11n).

**This is experimental kernel code. Keep a bootable USB copy of your working EFI before installing.**

## Tested
One RTL8192EE card on an AMD Hackintosh with macOS Tahoe 26.7.5:
- Scan, WPA2 join, DHCP and internet traffic
- About 2 ms ping to the router, no packet loss
- Upload about 48 Mbit/s

## Known limits
- Download speed varied between 15 and 45 Mbit/s. The cause is not known yet.
- Not tested: turning Wi-Fi off and on, sleep/wake, long use, WPA3, AirDrop, and other macOS versions.
- The hardware tests ran on the build before the version number changed; the driver code is the same.
- The other Realtek cards supported by AirPort-RTW are still included, but were not tested with this build.

## Install
1. Extract the ZIP and copy `AirPortRTW.kext` to `EFI/OC/Kexts/`.
2. Sonoma, Sequoia and Tahoe also need `IOSkywalkFamily.kext` and `IO80211FamilyLegacy.kext` from OpenCore Legacy Patcher, plus a Kernel → Block entry for `com.apple.iokit.IOSkywalkFamily` (strategy `Exclude`). These are not in the ZIP.
3. In Kernel → Add, use this order: `IOSkywalkFamily`, `IO80211FamilyLegacy`, `AirPortRTW`.
4. Restart and connect from the Wi-Fi menu.

See `docs/INSTALLATION.md` for details and `docs/RTL8192EE.md` for technical notes.

## Source and licenses
Built from this tag. The RTL8192EE core is Linux v6.17 `rtlwifi` (GPL-2.0), fetched and patched by `scripts/fetch-rtlwifi.sh`. The Realtek firmware is embedded unmodified; its license is inside the kext under `Contents/Resources/Notices/`.

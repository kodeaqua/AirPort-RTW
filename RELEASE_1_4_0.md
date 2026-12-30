# AirPort-RTW 1.4.0

This update adds native support for the **Realtek RTL8192EE** PCIe card (`10ec:818b`, 2.4 GHz, 802.11n).

**This is experimental kernel code. Keep a bootable USB copy of your working EFI before installing.**

## Tested
One RTL8192EE card on an AMD Hackintosh with macOS Tahoe 26.7.5:
- Scan, WPA2 join, DHCP and internet traffic
- About 2 ms ping to the router when idle; at most 1 of 50 packets lost in a run
- Turning Wi-Fi off and on, and a one-minute sleep: reconnects on its own in about 2 seconds
- Download 13-49 Mbit/s, upload 27-58 Mbit/s, varying between runs on a shared 2.4 GHz channel

## Known limits
- One download and two uploads stalled briefly during testing. The cause is not known.
- Reconnecting after sleep needs "Automatically join this network" turned on for that network.
- Not tested: long sleep, long use, use without Ethernet connected, WPA3, AirDrop, and other macOS versions.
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

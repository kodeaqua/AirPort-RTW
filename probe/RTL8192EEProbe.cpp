// SPDX-License-Identifier: GPL-2.0
// Bring-up probe for the RTL8192EE PCIe card. At load it only identifies the chip and reads the MAC
// from efuse. Firmware, DMA and radio run on demand (rtlscan tool), never at boot, so a panic there
// cannot become a boot loop. Results: ioreg -r -c RTL8192EEProbe -l
// Register sequence from Linux v6.12 rtlwifi (efuse.c, rtl8192ee/reg.h, rtl8192ee/hw.c).
#include "rtl8192ee_efuse.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/pci/IOPCIDevice.h>

enum {
    REG_SYS_FUNC_EN = 0x02, REG_SYS_CLKR = 0x08, REG_9346CR = 0x0A, REG_EFUSE_CTRL = 0x30,
    REG_EFUSE_ACCESS = 0xCF, REG_SYS_CFG1 = 0xF0,
    FEN_ELDR = 1 << 12, ANA8M = 1 << 1, LOADER_CLK_EN = 1 << 5,
};

IOReturn RTL8192EERunScan(IOService *owner, IOPCIDevice *pci);

class RTL8192EEProbe : public IOService {
    OSDeclareDefaultStructors(RTL8192EEProbe)
public:
    bool start(IOService *provider) override;
    IOReturn setProperties(OSObject *properties) override;

private:
    uint32_t _busy = 0;
    IOMemoryMap *_map = nullptr;
    volatile uint8_t *_mmio = nullptr;

    uint8_t  r8(int r)  { return *(_mmio + r); }
    uint16_t r16(int r) { return *(volatile uint16_t *)(_mmio + r); }
    uint32_t r32(int r) { return *(volatile uint32_t *)(_mmio + r); }
    void w8(int r, uint8_t v)   { *(_mmio + r) = v; OSSynchronizeIO(); (void)r8(r); }
    void w16(int r, uint16_t v) { *(volatile uint16_t *)(_mmio + r) = v; OSSynchronizeIO(); (void)r16(r); }

    const char *identify(IOPCIDevice *pci);
    bool efuseByte(uint16_t addr, uint8_t *val);
};
OSDefineMetaClassAndStructors(RTL8192EEProbe, IOService)

bool RTL8192EEProbe::efuseByte(uint16_t addr, uint8_t *val)
{
    w8(REG_EFUSE_CTRL + 1, addr & 0xFF);
    w8(REG_EFUSE_CTRL + 2, ((addr >> 8) & 0x03) | (r8(REG_EFUSE_CTRL + 2) & 0xFC));
    w8(REG_EFUSE_CTRL + 3, r8(REG_EFUSE_CTRL + 3) & 0x7F);
    for (int i = 0; i < 10000; i++) {
        if (r32(REG_EFUSE_CTRL) & 0x80000000) {
            IODelay(50);
            *val = r32(REG_EFUSE_CTRL) & 0xFF;
            return true;
        }
    }
    return false;
}

const char *RTL8192EEProbe::identify(IOPCIDevice *pci)
{
    const uint32_t id = pci->configRead32(kIOPCIConfigVendorID);
    setProperty("ConfigID", id, 32);
    if (id != 0x818B10EC) return "config space is not 10ec:818b (card masked or powered off)";

    _map = pci->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress2);
    if (!_map || _map->getLength() < 0x1000) return "BAR2 mapping failed";
    _mmio = (volatile uint8_t *)_map->getVirtualAddress();

    const uint32_t cfg = r32(REG_SYS_CFG1);
    setProperty("SYS_CFG1", cfg, 32);
    if (cfg == 0xFFFFFFFF || cfg == 0) return "MMIO not responding";

    const uint8_t boot = r8(REG_9346CR);
    setProperty("REG_9346CR", boot, 8);
    if (boot & (1 << 4)) return "card boots from EEPROM, unsupported (same as Linux)";
    if (!(boot & (1 << 5))) return "autoload failed";

    // efuse_power_switch(read, on)
    w8(REG_EFUSE_ACCESS, 0x69);
    w16(REG_SYS_FUNC_EN, r16(REG_SYS_FUNC_EN) | FEN_ELDR);
    w16(REG_SYS_CLKR, r16(REG_SYS_CLKR) | LOADER_CLK_EN | ANA8M);
    uint8_t *map = (uint8_t *)IOMalloc(kEfuseMapSize);
    if (!map) { w8(REG_EFUSE_ACCESS, 0); return "out of memory"; }
    const bool ok = rtl8192ee_efuse_decode([this](uint16_t a, uint8_t *v) { return efuseByte(a, v); }, map);
    w8(REG_EFUSE_ACCESS, 0);

    const char *result = "OK";
    if (!ok) {
        result = "efuse read timeout";
    } else {
        const uint16_t eid = (uint16_t)(map[0] | map[1] << 8);
        setProperty("EepromID", eid, 16);
        setProperty("EfuseMap", map, kEfuseMapSize);
        setProperty("MAC", map + kEepromMac, 6);
        if (eid != kEepromId) result = "unexpected EEPROM ID";
    }
    IOFree(map, kEfuseMapSize);
    return result;
}

bool RTL8192EEProbe::start(IOService *provider)
{
    IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
    if (!pci || !IOService::start(provider)) return false;
    const bool wasEnabled = pci->setMemoryEnable(true);
    const char *result = identify(pci);
    _mmio = nullptr;
    OSSafeReleaseNULL(_map);
    if (!wasEnabled) pci->setMemoryEnable(false);
    setProperty("Result", result);
    IOLog("RTL8192EEProbe: %s\n", result);
    registerService();  // stay attached on failure so the result is visible in ioreg
    return true;
}

IOReturn RTL8192EEProbe::setProperties(OSObject *properties)
{
    OSDictionary *d = OSDynamicCast(OSDictionary, properties);
    if (!d || d->getObject("Scan") != kOSBooleanTrue) return kIOReturnBadArgument;
    const IOReturn priv = IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator);
    if (priv != kIOReturnSuccess) return priv;
    IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, getProvider());
    if (!pci || isInactive()) return kIOReturnNotReady;
    if (__atomic_exchange_n(&_busy, 1, __ATOMIC_ACQUIRE)) return kIOReturnBusy;
    pci->setMemoryEnable(true);
    const IOReturn ret = RTL8192EERunScan(this, pci);
    __atomic_store_n(&_busy, 0, __ATOMIC_RELEASE);
    return ret;
}

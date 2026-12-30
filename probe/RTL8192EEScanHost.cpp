// SPDX-License-Identifier: GPL-2.0
// PCI/DMA backend for the compat layer plus registry output, used by the probe's scan self test.
// Single run at a time; every callback runs in a thread context, so an IOLock is enough.
#include "RTW88IEEE80211.hpp"
#include "RTW88DMAIndex.hpp"
#include "rtl8192ee_scan.h"
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
extern "C" {
#include "../compat/rtw88_compat.h"
void rtl8192ee_scan(struct pci_dev *pdev, struct scan_result *r);
}

class ScanHost final : public RTW88HwOps {
public:
    IOPCIDevice *pci = nullptr;
    volatile void *mmio = nullptr;
    IOLock *lock = nullptr;
    RTW88DMA::Index<RTW88DMAEntry> dma;

    UInt8  pciReadByte(int o) override  { return pci->configRead8((UInt8)o); }
    UInt16 pciReadWord(int o) override  { return pci->configRead16((UInt8)o); }
    UInt32 pciReadDword(int o) override { return pci->configRead32((UInt8)o); }
    void pciWriteByte(int o, UInt8 v) override   { pci->configWrite8((UInt8)o, v); }
    void pciWriteWord(int o, UInt16 v) override  { pci->configWrite16((UInt8)o, v); }
    void pciWriteDword(int o, UInt32 v) override { pci->configWrite32((UInt8)o, v); }
    int pciFindCapability(int cap) override
    {
        UInt8 off = 0;
        return pci->findPCICapability((UInt8)cap, &off) ? off : 0;
    }
    volatile void *mmioBase() const override { return mmio; }
    void resumeTxIfStalled() override {}

    static void destroy(RTW88DMAEntry *e)
    {
        e->desc->complete(); e->desc->release(); IOFree(e, sizeof(*e));
    }
    void *allocCoherent(size_t size, IOPhysicalAddress *phys) override { return alloc(size, 0, nullptr, phys); }
    void *allocBounce(size_t size, IOPhysicalAddress *phys, void *orig) override
    {
        return alloc(size, RTW88DMA::classFor(size), orig, phys);
    }
    void *alloc(size_t size, unsigned cls, void *orig, IOPhysicalAddress *phys)
    {
        IOLockLock(lock);
        RTW88DMAEntry *e = dma.poolGet(cls);
        IOLockUnlock(lock);
        if (!e) {
            const size_t bytes = cls ? RTW88DMA::kClassBytes[cls - 1] : size;
            /* Page aligned (rtlwifi wants rings on 256 bytes) and below 4 GB. */
            IOBufferMemoryDescriptor *d = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,
                kIOMemoryPhysicallyContiguous | kIODirectionInOut, bytes, 0xFFFFF000ULL);
            if (!d) return nullptr;
            if (d->prepare() != kIOReturnSuccess) { d->release(); return nullptr; }
            e = (RTW88DMAEntry *)IOMallocZero(sizeof(*e));
            if (!e) { d->complete(); d->release(); return nullptr; }
            e->desc = d; e->virt = d->getBytesNoCopy(); e->phys = d->getPhysicalAddress(); e->cls = cls;
            memset(e->virt, 0, bytes);
        }
        e->size = size; e->orig_va = orig;
        IOLockLock(lock);
        dma.insert(e);
        IOLockUnlock(lock);
        if (phys) *phys = e->phys;
        return e->virt;
    }
    void release(RTW88DMAEntry *e)      /* lock held on entry, dropped on return */
    {
        bool pooled = true;
        if (e) { dma.remove(e); pooled = dma.poolPut(e); }
        IOLockUnlock(lock);
        if (!pooled) destroy(e);
    }
    void freeCoherent(size_t, void *virt, IOPhysicalAddress) override { IOLockLock(lock); release(dma.findVirt(virt)); }
    void freeCoherentByPhys(IOPhysicalAddress p) override { IOLockLock(lock); release(dma.findPhys(p)); }
    void setBounceOrigVA(IOPhysicalAddress p, void *orig) override
    {
        IOLockLock(lock);
        if (RTW88DMAEntry *e = dma.findPhys(p)) e->orig_va = orig;
        IOLockUnlock(lock);
    }
    void syncBounceForCpu(IOPhysicalAddress p, size_t size) override
    {
        IOLockLock(lock);
        RTW88DMAEntry *e = dma.findPhys(p);
        if (e && e->orig_va) memcpy(e->orig_va, e->virt, size < e->size ? size : e->size);
        IOLockUnlock(lock);
    }
    unsigned freeAll()
    {
        unsigned leaked = 0;
        for (RTW88DMAEntry *e = dma.drainAll(), *n; e; e = n) { n = e->next; destroy(e); leaked++; }
        for (RTW88DMAEntry *e = dma.drainPool(), *n; e; e = n) { n = e->next; destroy(e); }
        return leaked;
    }
};
static ScanHost s_host;     /* the DMA hash table is too big for the kernel stack */

static void setNum(IOService *s, const char *k, uint64_t v) { s->setProperty(k, v, 32); }

IOReturn RTL8192EERunScan(IOService *owner, IOPCIDevice *pci)
{
    if (pci->configRead32(kIOPCIConfigVendorID) != 0x818B10EC) return kIOReturnNoDevice;
    IOReturn ret = kIOReturnNoMemory;
    IOMemoryMap *map = pci->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress2);
    scan_result *r = (scan_result *)IOMallocZero(sizeof(*r));
    struct pci_dev *pdev = (struct pci_dev *)IOMallocZero(sizeof(*pdev));
    s_host.lock = IOLockAlloc();
    const UInt16 cmd = pci->configRead16(kIOPCIConfigCommand);

    if (map && r && pdev && s_host.lock) {
        s_host.pci = pci;
        s_host.mmio = (volatile void *)map->getVirtualAddress();
        g_pci_dev_instance = &s_host;
        rtw88_pci_io_ops = &_pci_io_ops;
        rtw88_dma_ops = &_dma_ops;
        pdev->vendor = 0x10EC;
        pdev->device = 0x818B;
        pdev->kext_dev = &s_host;
        pdev->resource[2] = (resource_size_t)s_host.mmio;
        pdev->resource_len[2] = map->getLength();
        /* We poll, so nobody would acknowledge a legacy interrupt: keep INTx off (command bit 10). */
        pci->configWrite16(kIOPCIConfigCommand, cmd | 0x0400);

        if (rtw88_compat_init() == 0) {
            rtl8192ee_scan(pdev, r);
            rtw88_compat_exit();
            ret = kIOReturnSuccess;
        }
        pci->configWrite16(kIOPCIConfigCommand, cmd & ~kIOPCICommandBusMaster);
        setNum(owner, "ScanDmaLeaked", s_host.freeAll());
        g_pci_dev_instance = nullptr;
        rtw88_pci_io_ops = nullptr;
        rtw88_dma_ops = nullptr;

        setNum(owner, "ScanProbeRet", (uint32_t)r->probe_ret);
        setNum(owner, "ScanStartRet", (uint32_t)r->start_ret);
        setNum(owner, "ScanAddIfRet", (uint32_t)r->addif_ret);
        setNum(owner, "ScanFwVersion", r->fw_version);
        setNum(owner, "ScanMCUFWDL", r->mcufwdl);
        setNum(owner, "ScanCR", r->cr);
        setNum(owner, "ScanRCR", r->rcr);
        setNum(owner, "ScanRxIdx", r->rx_idx);
        setNum(owner, "ScanFrames", r->frames);
        setNum(owner, "ScanBeacons", r->beacons);
        if (OSArray *a = OSArray::withCapacity(kScanMaxAps)) {
            for (uint32_t i = 0; i < r->n_aps; i++) {
                char line[96];
                const scan_ap &p = r->ap[i];
                snprintf(line, sizeof line, "ch%-2u %4d dBm x%-3u %02x:%02x:%02x:%02x:%02x:%02x %s", p.channel, p.signal,
                         p.frames, p.bssid[0], p.bssid[1], p.bssid[2], p.bssid[3], p.bssid[4], p.bssid[5], p.ssid);
                if (OSString *s = OSString::withCString(line)) { a->setObject(s); s->release(); }
            }
            owner->setProperty("ScanAPs", a);
            a->release();
        }
        owner->setProperty("ScanChannelFrames", r->channel_frames, sizeof r->channel_frames);
    }
    if (s_host.lock) { IOLockFree(s_host.lock); s_host.lock = nullptr; }
    if (pdev) IOFree(pdev, sizeof(*pdev));
    if (r) IOFree(r, sizeof(*r));
    OSSafeReleaseNULL(map);
    return ret;
}

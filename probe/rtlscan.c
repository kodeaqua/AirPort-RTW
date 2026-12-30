// SPDX-License-Identifier: GPL-2.0
// Asks the loaded RTL8192EEProbe kext to run its bring-up and passive scan. Needs sudo.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
int main(void)
{
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("RTL8192EEProbe"));
    if (!s) { fputs("RTL8192EEProbe is not loaded\n", stderr); return 1; }
    kern_return_t kr = IORegistryEntrySetCFProperty(s, CFSTR("Scan"), kCFBooleanTrue);
    printf("scan: 0x%08x%s\n", kr, kr == kIOReturnNotPrivileged ? " (run with sudo)" : "");
    return kr != KERN_SUCCESS;
}

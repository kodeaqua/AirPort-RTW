#!/bin/sh
# Fetch the Linux rtlwifi source (RTL8192EE core) at a pinned tag, then apply patches/rtlwifi.
set -eu
cd "$(dirname -- "$0")/.."
TAG=v6.17
D=rtlwifi-stable
if [ ! -d $D/.git ]; then
  git init -q $D
  git -C $D config core.sparseCheckout true
  echo '/drivers/net/wireless/realtek/rtlwifi/' > $D/.git/info/sparse-checkout
fi
git -C $D rev-parse -q --verify "refs/tags/$TAG" >/dev/null ||
  git -C $D -c protocol.version=2 fetch -q --depth 1 --filter=blob:none https://github.com/torvalds/linux.git "refs/tags/$TAG:refs/tags/$TAG"
git -C $D config remote.origin.url https://github.com/torvalds/linux.git
git -C $D config remote.origin.promisor true
git -C $D config remote.origin.partialclonefilter blob:none
git -C $D checkout -q --force --detach "$TAG"
for p in patches/rtlwifi/*.patch; do git -C $D apply "../$p"; done
if [ ! -s firmware/rtl8192eefw.bin ]; then
  # linux-firmware WHENCE: rtl8192eefw.bin is a link to rtl8192eu_nic.bin
  curl -fsSL -o firmware/rtl8192eefw.bin.tmp https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain/rtlwifi/rtl8192eu_nic.bin
  mv firmware/rtl8192eefw.bin.tmp firmware/rtl8192eefw.bin
fi
echo "rtlwifi $TAG ready"

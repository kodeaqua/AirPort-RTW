// SPDX-License-Identifier: GPL-2.0
// Full core bring-up (firmware, MAC/BB/RF init) and a passive scan of channels 1-13, driven through
// rtlwifi's mac80211 ops. Interrupts are polled, nothing is transmitted.
#include "wifi.h"
#include "pci.h"
#include "rtl8192ee/reg.h"
#include "rtl8192ee_scan.h"

int  rtl8192ee_core_probe(struct pci_dev *pdev);
void rtl8192ee_core_remove(struct pci_dev *pdev);
void rtw88_trigger_interrupt(void);
struct rtw88_hw_callbacks {     /* layout from rtw88_compat.c */
    void (*rx_frame)(void *ctx, struct sk_buff *skb);
    void (*tx_status)(void *ctx, struct sk_buff *skb);
    void (*scan_done)(void *ctx, bool aborted);
};
void rtw88_set_hw_callbacks(struct rtw88_hw_callbacks *cbs, void *ctx);

static void scan_rx(void *ctx, struct sk_buff *skb)
{
    struct scan_result *r = ctx;
    r->frames++;
    scan_add_frame(r, skb->data, skb->len, IEEE80211_SKB_RXCB(skb)->signal);
    kfree_skb(skb);
}
static struct rtw88_hw_callbacks s_cbs = { .rx_frame = scan_rx };

void rtl8192ee_scan(struct pci_dev *pdev, struct scan_result *r)
{
    struct ieee80211_vif *vif = NULL;
    u16 cmd;

    pr_info("8192ee scan: probe\n");
    r->probe_ret = rtl8192ee_core_probe(pdev);
    if (r->probe_ret) return;
    struct ieee80211_hw *hw = pci_get_drvdata(pdev);
    struct rtl_priv *rtlpriv = rtl_priv(hw);
    rtw88_set_hw_callbacks(&s_cbs, r);

    pr_info("8192ee scan: start\n");
    r->start_ret = hw->ops->start(hw);
    r->fw_version = rtlpriv->rtlhal.fw_version << 16 | rtlpriv->rtlhal.fw_subversion;
    r->mcufwdl = rtl_read_dword(rtlpriv, REG_MCUFWDL);
    r->cr = rtl_read_dword(rtlpriv, REG_CR);
    pr_info("8192ee scan: start ret=%d MCUFWDL=%08x CR=%08x\n", r->start_ret, r->mcufwdl, r->cr);
    if (r->start_ret) goto out;

    vif = kzalloc(sizeof(*vif) + hw->vif_data_size, GFP_KERNEL);
    if (!vif) { r->addif_ret = -ENOMEM; goto out; }
    vif->type = NL80211_IFTYPE_STATION;
    memcpy(vif->addr, hw->wiphy->perm_addr, ETH_ALEN);
    r->addif_ret = hw->ops->add_interface(hw, vif);
    if (r->addif_ret) goto out;

    hw->ops->sw_scan_start(hw, vif, vif->addr);
    struct ieee80211_supported_band *band = hw->wiphy->bands[NL80211_BAND_2GHZ];
    for (int c = 0; c < kScanChannels && c < band->n_channels; c++) {
        u32 before = r->frames;
        hw->conf.chandef.chan = &band->channels[c];
        hw->conf.chandef.width = NL80211_CHAN_WIDTH_20_NOHT;
        hw->conf.chandef.center_freq1 = band->channels[c].center_freq;
        hw->ops->config(hw, -1, IEEE80211_CONF_CHANGE_CHANNEL);
        for (int i = 0; i < 50; i++) {      /* 250 ms: two beacon intervals */
            rtw88_trigger_interrupt();
            IOSleep(5);
        }
        r->channel_frames[c] = r->frames - before;
    }
    r->rcr = rtl_read_dword(rtlpriv, REG_RCR);
    r->rx_idx = rtl_read_dword(rtlpriv, REG_RXQ_TXBD_IDX);
    hw->ops->sw_scan_complete(hw, vif);
    hw->ops->remove_interface(hw, vif);

out:
    pr_info("8192ee scan: %u frames, %u beacons, stopping\n", r->frames, r->beacons);
    hw->ops->stop(hw, false);
    /* A failed init may leave the chip's DMA running: cut bus mastering before the rings are freed. */
    pci_read_config_word(pdev, PCI_COMMAND, &cmd);
    pci_write_config_word(pdev, PCI_COMMAND, cmd & ~PCI_COMMAND_MASTER);
    IOSleep(20);
    rtw88_set_hw_callbacks(NULL, NULL);
    rtl8192ee_core_remove(pdev);
    kfree(vif);
    pr_info("8192ee scan: done\n");
}

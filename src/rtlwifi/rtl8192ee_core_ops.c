// SPDX-License-Identifier: GPL-2.0
// Connects the AirPortRTW frontend to the rtlwifi RTL8192EE core. This is the part of mac80211
// that rtlwifi relies on and the frontend (written for rtw88) does not provide.
#include "wifi.h"
#include "rtl8192ee/../pci.h"    /* plain "pci.h" finds the Linux shim */
#include "base.h"
#include "rtw88_core_ops.h"

int  rtl8192ee_core_probe(struct pci_dev *pdev);
void rtl8192ee_core_remove(struct pci_dev *pdev);
extern const struct rate_control_ops *rtlwifi_rate_ops;

static struct ieee80211_hw *s_hw;
static struct ieee80211_ops s_ops;      /* rtl_ops with the overrides below */
static const struct ieee80211_ops *s_rtl;

/* ---- ieee80211_ops overrides ---- */

static void ee_configure_filter(struct ieee80211_hw *hw, unsigned int changed, unsigned int *total, u64 mc)
{
    /* rtlwifi drops broadcast together with multicast, which would kill ARP and DHCP. */
    s_rtl->configure_filter(hw, changed & ~FIF_ALLMULTI, total, mc);
}

static void ee_bss_info_changed(struct ieee80211_hw *hw, struct ieee80211_vif *vif,
                                struct ieee80211_bss_conf *conf, u64 changed)
{
    /* mac80211 reports these once the peer is known; the frontend only says ASSOC. */
    if ((changed & BSS_CHANGED_ASSOC) && vif->cfg.assoc)
        changed |= BSS_CHANGED_BSSID | BSS_CHANGED_HT | BSS_CHANGED_BASIC_RATES;
    s_rtl->bss_info_changed(hw, vif, conf, changed);
}

static int ee_sta_remove(struct ieee80211_hw *hw, struct ieee80211_vif *vif, struct ieee80211_sta *sta)
{
    struct rtl_priv *rtlpriv = rtl_priv(hw);
    unsigned long flags;
    int ret = s_rtl->sta_remove(hw, vif, sta);
    /* The caller frees sta next. It is already unregistered, so wait out the two users that
     * may have looked it up before: the watchdog work and the RX interrupt. */
    flush_workqueue(rtlpriv->works.rtl_wq);
    spin_lock_irqsave(&rtlpriv->locks.irq_th_lock, flags);
    spin_unlock_irqrestore(&rtlpriv->locks.irq_th_lock, flags);
    return ret;
}

/* ---- lifecycle ---- */

static int ee_probe(void *pdev)
{
    int ret = rtl8192ee_core_probe(pdev);
    if (ret) return ret;
    s_hw = pci_get_drvdata(pdev);
    s_rtl = s_hw->ops;
    s_ops = *s_rtl;
    s_ops.configure_filter = ee_configure_filter;
    s_ops.bss_info_changed = ee_bss_info_changed;
    s_ops.sta_remove = ee_sta_remove;
    s_hw->ops = &s_ops;
    return 0;
}

static void ee_remove(void *pdev)
{
    s_hw = NULL;
    rtl8192ee_core_remove(pdev);
}

/* ---- channel, scan, link ---- */

static void ee_set_channel(struct ieee80211_hw *hw)
{
    s_rtl->config(hw, -1, IEEE80211_CONF_CHANGE_CHANNEL);
}

static bool ee_is_scanning(void) { return s_hw && rtl_mac(rtl_priv(s_hw))->act_scanning; }
static bool ee_hw_scan_supported(struct ieee80211_hw *hw) { return false; }

static void ee_scan_beacons(struct ieee80211_hw *hw, unsigned int promisc)
{
    s_rtl->configure_filter(hw, FIF_BCN_PRBRESP_PROMISC, &promisc, 0);
}

static void ee_sw_scan_start(struct ieee80211_hw *hw, struct ieee80211_vif *vif)
{
    /* Under heavy traffic rtlwifi silently skips the channel changes; the frontend would then
     * file everything it hears under the wrong channel. */
    rtl_priv(hw)->link_info.higher_busytraffic = false;
    s_rtl->sw_scan_start(hw, vif, vif->addr);
    ee_scan_beacons(hw, FIF_BCN_PRBRESP_PROMISC);
}

static void ee_sw_scan_complete(struct ieee80211_hw *hw, struct ieee80211_vif *vif)
{
    rtl_priv(hw)->link_info.higher_busytraffic = false;     /* else the link state is not restored */
    s_rtl->sw_scan_complete(hw, vif);
    ee_scan_beacons(hw, 0);
}

static int ee_restore_interface(struct ieee80211_hw *hw, struct ieee80211_vif *vif)
{
    rtl_priv(hw)->cfg->ops->set_network_type(hw, vif->type);
    ee_set_channel(hw);
    return 0;
}

static int ee_set_station_mac(struct ieee80211_hw *hw, struct ieee80211_vif *vif, const uint8_t *mac)
{
    struct rtl_priv *rtlpriv = rtl_priv(hw);
    int ret = -EBUSY;
    mutex_lock(&rtlpriv->locks.conf_mutex);
    if (!is_hal_stop(rtl_hal(rtlpriv)) && !rtl_mac(rtlpriv)->act_scanning) {
        memcpy(vif->addr, mac, ETH_ALEN);
        memcpy(rtl_mac(rtlpriv)->mac_addr, mac, ETH_ALEN);
        rtlpriv->cfg->ops->set_hw_reg(hw, HW_VAR_ETHER_ADDR, rtl_mac(rtlpriv)->mac_addr);
        ret = 0;
    }
    mutex_unlock(&rtlpriv->locks.conf_mutex);
    return ret;
}

static void ee_tune(struct ieee80211_hw *hw, struct ieee80211_vif *vif, const uint8_t *bssid)
{
    struct rtl_priv *rtlpriv = rtl_priv(hw);
    ee_set_channel(hw);
    mutex_lock(&rtlpriv->locks.conf_mutex);
    memcpy(rtl_mac(rtlpriv)->bssid, bssid, ETH_ALEN);
    rtlpriv->cfg->ops->set_hw_reg(hw, HW_VAR_BSSID, rtl_mac(rtlpriv)->bssid);
    mutex_unlock(&rtlpriv->locks.conf_mutex);
}

/* ---- TX ---- */

static uint32_t ee_tx_avail(void)
{
    if (!s_hw) return 0;
    struct rtl8192_tx_ring *ring = &rtl_pcidev(rtl_pcipriv(s_hw))->tx_ring[BE_QUEUE];
    const u32 used = skb_queue_len(&ring->queue) + 1;       /* one slot always stays empty */
    return ring->entries > used ? ring->entries - used : 0;
}

static int ee_tx_busy(void)
{
    return s_hw && skb_queue_len(&rtl_pcidev(rtl_pcipriv(s_hw))->tx_ring[BE_QUEUE].queue) != 0;
}

/* Consumes skb on every path. rtlwifi rings the doorbell per frame, so kick has no effect. */
static int ee_tx_write(struct ieee80211_hw *hw, struct ieee80211_sta *sta, struct sk_buff *skb, bool kick)
{
    struct rtl_priv *rtlpriv = rtl_priv(hw);
    struct ieee80211_tx_rate_control txrc = {
        .hw = hw, .skb = skb, .sband = hw->wiphy->bands[NL80211_BAND_2GHZ],
        .short_preamble = rtl_mac(rtlpriv)->short_preamble,
    };
    struct ieee80211_tx_control control = { .sta = sta };

    /* rtl_op_tx leaks the frame when the ring is full. */
    if (ee_tx_avail() == 0) {
        ieee80211_free_txskb(hw, skb);
        return -ENOSPC;
    }
    /* Leaves index 0 (fixed low rate) for EAPOL, DHCP and ARP; otherwise firmware picks the rate. */
    rtlwifi_rate_ops->get_rate(rtlpriv, sta, NULL, &txrc);
    s_rtl->tx(hw, &control, skb);
    return 0;
}

static bool ee_tx_flush(struct ieee80211_hw *hw) { return true; }

/* ---- info ---- */

static void ee_get_fw_version(struct rtw_dev *priv, uint16_t *version, uint8_t *sub)
{
    if (version) *version = s_hw ? rtl_hal(rtl_priv(s_hw))->fw_version : 0;
    if (sub) *sub = s_hw ? (uint8_t)rtl_hal(rtl_priv(s_hw))->fw_subversion : 0;
}

static void ee_get_chip_name(struct rtw_dev *priv, char *buf, size_t size)
{
    if (buf && size) strlcpy(buf, "RTL8192EE", size);
}

static void ee_get_stats(struct rtw_dev *priv, uint32_t *tx, uint32_t *rx)
{
    if (tx) *tx = s_hw ? (uint32_t)rtl_priv(s_hw)->stats.txbytesunicast : 0;
    if (rx) *rx = s_hw ? (uint32_t)rtl_priv(s_hw)->stats.rxbytesunicast : 0;
}

static uint8_t ee_get_tx_nss(struct rtw_dev *priv)
{
    return s_hw && rtl_priv(s_hw)->phy.rf_type == RF_2T2R ? 2 : 1;
}

const struct rtw88_core_ops rtl8192ee_core_ops = {
    .name                           = "RTL8192EE",
    .probe                          = ee_probe,
    .remove                         = ee_remove,
    .is_scanning                    = ee_is_scanning,
    .hw_scan_supported              = ee_hw_scan_supported,
    .sw_scan_start                  = ee_sw_scan_start,
    .sw_scan_switch_channel         = ee_set_channel,
    .sw_scan_complete               = ee_sw_scan_complete,
    .restore_interface              = ee_restore_interface,
    .set_station_mac                = ee_set_station_mac,
    .connect_hw_setup               = ee_tune,
    .restore_connected_hw           = ee_tune,
    .restore_connected_hw_timeslice = ee_tune,
    .get_fw_version                 = ee_get_fw_version,
    .get_chip_name                  = ee_get_chip_name,
    .get_stats                      = ee_get_stats,
    .get_tx_nss                     = ee_get_tx_nss,
    .tx_avail                       = ee_tx_avail,
    .tx_busy                        = ee_tx_busy,
    .tx_write                       = ee_tx_write,
    .tx_flush                       = ee_tx_flush,
};

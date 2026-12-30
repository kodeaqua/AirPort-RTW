// SPDX-License-Identifier: GPL-2.0
// Out-of-line services rtlwifi expects from the Linux kernel, plus the RTL8192EE probe entry.
#include "wifi.h"
#include "pci.h"
#include "btcoexist/rtl_btc.h"

/* ---- IRQ ---- */
static irq_handler_t s_handler;
/* IRQ_WAKE_THREAD makes the compat layer run its TX-resume callback once descriptors are freed. */
static irqreturn_t rtlwifi_irq(int irq, void *dev)
{
    s_handler(irq, dev);
    return IRQ_WAKE_THREAD;
}
int rtlwifi_request_irq(irq_handler_t handler, void *dev)
{
    s_handler = handler;
    /* No threaded half: the "hard" handler already runs on the controller workloop thread,
     * and rtlwifi's irq_th_lock is a recursive mutex in this shim, so it may allocate. */
    return rtw88_devm_request_threaded_irq(NULL, 0, rtlwifi_irq, NULL, 0, "rtl8192ee", dev);
}
void rtlwifi_free_irq(void *dev) { rtw88_devm_free_irq(NULL, 0, dev); }

/* ---- rate control: called directly by the core glue, there is no mac80211 ---- */
const struct rate_control_ops *rtlwifi_rate_ops;
int ieee80211_rate_control_register(const struct rate_control_ops *ops) { rtlwifi_rate_ops = ops; return 0; }
void ieee80211_rate_control_unregister(const struct rate_control_ops *ops) { rtlwifi_rate_ops = NULL; }

/* ---- btcoexist is not built, see patches/rtlwifi/0001 ---- */
struct rtl_btc_ops *rtl_btc_get_ops_pointer(void) { return NULL; }

/* ---- regulatory: one device, one custom domain ---- */
static const struct ieee80211_regdomain *s_regd;

const struct ieee80211_reg_rule *freq_reg_info(struct wiphy *wiphy, u32 khz)
{
    for (u32 i = 0; s_regd && i < s_regd->n_reg_rules; i++) {
        const struct ieee80211_reg_rule *r = &s_regd->reg_rules[i];
        /* a 20 MHz channel has to fit */
        if (khz >= r->freq_range.start_freq_khz + 10000 && khz + 10000 <= r->freq_range.end_freq_khz)
            return r;
    }
    return ERR_PTR(-ERANGE);
}

void wiphy_apply_custom_regulatory(struct wiphy *wiphy, const struct ieee80211_regdomain *regd)
{
    s_regd = regd;
    for (int b = 0; b < NL80211_NUM_BANDS; b++) {
        struct ieee80211_supported_band *sband = wiphy->bands[b];
        for (int i = 0; sband && i < sband->n_channels; i++) {
            struct ieee80211_channel *ch = &sband->channels[i];
            const struct ieee80211_reg_rule *r = freq_reg_info(wiphy, MHZ_TO_KHZ(ch->center_freq));
            if (IS_ERR(r)) { ch->flags |= IEEE80211_CHAN_DISABLED; continue; }
            if (r->flags & NL80211_RRF_NO_IR) ch->flags |= IEEE80211_CHAN_NO_IR;
            if (r->flags & NL80211_RRF_NO_OFDM) ch->flags |= IEEE80211_CHAN_NO_OFDM;
            if (r->flags & NL80211_RRF_DFS) ch->flags |= IEEE80211_CHAN_RADAR;
            ch->max_reg_power = (int)r->power_rule.max_eirp / 100;
            ch->max_power = min(ch->max_power, ch->max_reg_power);
        }
    }
}

/* ---- probe entry ---- */
struct pci_driver *rtl92ee_driver_get(void);
int rtl_core_module_init_call(void);
void rtl_core_module_exit_call(void);
int rtl8192ee_core_probe(struct pci_dev *pdev)
{
    static struct pci_bus bus;  /* no bridge: keeps rtlwifi's ASPM code inactive */
    pdev->bus = &bus;
    rtl_core_module_init_call();
    struct pci_driver *drv = rtl92ee_driver_get();
    /* shortcut: no power saving, the radio stays on. Enable once joins and sleep/wake are solid. */
    struct rtl_mod_params *params = ((struct rtl_hal_cfg *)drv->id_table[0].driver_data)->mod_params;
    params->inactiveps = false;
    params->fwctrl_lps = false;
    int ret = drv->probe(pdev, &drv->id_table[0]);
    if (ret) rtl_core_module_exit_call();
    return ret;
}
void rtl8192ee_core_remove(struct pci_dev *pdev)
{
    rtl92ee_driver_get()->remove(pdev);
    rtl_core_module_exit_call();
}

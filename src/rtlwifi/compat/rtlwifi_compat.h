/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Extra Linux API used by rtlwifi but not by rtw88. Force-included after rtw88_compat.h
 * for rtlwifi objects only, so the rtw88 build is unaffected.
 */
#ifndef RTLWIFI_COMPAT_H
#define RTLWIFI_COMPAT_H
#include <sys/random.h>

#define CONFIG_PM_SLEEP 1
#ifndef MSEC_PER_SEC
#define MSEC_PER_SEC 1000
#endif
typedef s64 time64_t;

#ifndef ERANGE
#define ERANGE 34
#endif
#undef __always_inline
#define __always_inline inline __attribute__((always_inline))
#define noinline_for_stack __attribute__((__noinline__))
/* Linux passes printf arguments for the queue name. */
#define alloc_workqueue(fmt, flags, max, ...) alloc_workqueue("rtlwifi", flags, max)
/* Called explicitly from rtlwifi_glue.c. */
#undef module_init
#undef module_exit
#define module_init(fn) int fn##_call(void) { return fn(); }
#define module_exit(fn) void fn##_call(void) { fn(); }

/* ---- lists and skb queues ---- */
static inline size_t list_count_nodes(struct list_head *head)
{
    size_t n = 0;
    for (struct list_head *p = head->next; p != head; p = p->next) n++;
    return n;
}
static inline struct sk_buff *__skb_dequeue(struct sk_buff_head *q)
{
    struct sk_buff *skb = skb_peek(q);
    if (skb) __skb_unlink(skb, q);
    return skb;
}
static inline bool skb_queue_is_last(const struct sk_buff_head *q, const struct sk_buff *skb)
{
    return skb->list.next == &q->list;
}
#define skb_queue_walk(q, skb) \
    for ((skb) = container_of((q)->list.next, struct sk_buff, list); \
         &(skb)->list != &(q)->list; \
         (skb) = container_of((skb)->list.next, struct sk_buff, list))

/* ---- tasklets: the shim runs them synchronously ---- */
#define tasklet_setup(t, cb) \
    tasklet_init((t), (void (*)(unsigned long))(void *)(cb), (unsigned long)(t))
#define from_tasklet(var, t, field) container_of(t, __typeof__(*var), field)

/* ---- IRQ: runs on the controller workloop thread, see rtlwifi_glue.c ---- */
int rtlwifi_request_irq(irq_handler_t handler, void *dev);
void rtlwifi_free_irq(void *dev);
#define request_irq(irq, handler, flags, name, dev) rtlwifi_request_irq(handler, dev)
#define free_irq(irq, dev) rtlwifi_free_irq(dev)

/* ---- DMA: rtlwifi relies on unmap to make RX data visible, the shim's bounce
 * buffers are copied back only by an explicit sync. ---- */
static inline void rtlwifi_dma_unmap(struct device *dev, dma_addr_t a, size_t len, int dir)
{
    if (dir == DMA_FROM_DEVICE) dma_sync_single_for_cpu(dev, a, len, dir);
    dma_unmap_single(dev, a, len, dir);
}
#define dma_unmap_single rtlwifi_dma_unmap

/* ---- PCI ----
 * shortcut: the HwOps accessors truncate offsets to 8 bits, so extended config space (0x719,
 * DMA64 fetch bit) must not reach them. Use IOPCIDevice::extendedConfig* if it is ever needed. */
static inline int rtlwifi_cfg_read8(struct pci_dev *d, int off, u8 *v)
{
    if (off > 0xff) { *v = 0; return -EINVAL; }
    return pci_read_config_byte(d, off, v);
}
static inline int rtlwifi_cfg_write8(struct pci_dev *d, int off, u8 v)
{
    return off > 0xff ? -EINVAL : pci_write_config_byte(d, off, v);
}
#define pci_read_config_byte rtlwifi_cfg_read8
#define pci_write_config_byte rtlwifi_cfg_write8

#define PCI_EXP_LNKCTL_ASPMC 0x0003
#define PCI_EXP_LNKCTL_CCC   0x0040
static inline int rtlwifi_pcie_rmw(struct pci_dev *d, int pos, u16 clear, u16 set)
{
    u16 v;
    int cap = pci_find_capability(d, PCI_CAP_ID_EXP);
    if (!cap || pci_read_config_word(d, cap + pos, &v)) return -EINVAL;
    return pci_write_config_word(d, cap + pos, (v & ~clear) | set);
}
static inline int rtlwifi_pcie_read(struct pci_dev *d, int pos, u16 *v)
{
    int cap = pci_find_capability(d, PCI_CAP_ID_EXP);
    *v = 0;
    return cap ? pci_read_config_word(d, cap + pos, v) : -EINVAL;
}
#define pcie_capability_clear_and_set_word rtlwifi_pcie_rmw
#define pcie_capability_read_word rtlwifi_pcie_read
#define pcie_capability_set_word(d, pos, set) rtlwifi_pcie_rmw(d, pos, 0, set)
#define pcie_capability_clear_word(d, pos, clr) rtlwifi_pcie_rmw(d, pos, clr, 0)
#define PCI_SLOT(devfn) (((devfn) >> 3) & 0x1f)
#define PCI_FUNC(devfn) ((devfn) & 7)
#define pci_name(d) "rtl8192ee"
#define pci_resource_flags(d, bar) 0UL
#undef module_pci_driver
#define module_pci_driver(drv) struct pci_driver *drv##_get(void) { return &drv; }

/* ---- misc helpers ---- */
#define get_random_bytes(buf, len) read_random(buf, (u_int)(len))
static inline u16 be16_to_cpup(const __be16 *p) { return be16_to_cpu(*p); }
#define ether_addr_equal_64bits ether_addr_equal
#define ether_addr_equal_unaligned ether_addr_equal

struct iphdr {
    u8 ihl:4, version:4;
    u8 tos;
    __be16 tot_len, id, frag_off;
    u8 ttl, protocol;
    u16 check;
    __be32 saddr, daddr;
} __packed;
struct udphdr { __be16 source, dest, len; u16 check; } __packed;
#ifndef IPPROTO_UDP
#define IPPROTO_UDP 17
#endif

/* ---- 802.11 frames ---- */
#define IEEE80211_SCTL_FRAG 0x000F
#define IEEE80211_ADDBA_PARAM_TID_MASK 0x003C
#define IEEE80211_MAX_AMPDU_BUF_HT 0x40
#define WLAN_CATEGORY_HT 7
#define WLAN_HT_ACTION_SMPS 1
#define WLAN_HT_SMPS_CONTROL_DISABLED 0
#define WLAN_HT_SMPS_CONTROL_STATIC 1
#define WLAN_HT_SMPS_CONTROL_DYNAMIC 3
#define WLAN_REASON_QSTA_TIMEOUT 39

struct ieee80211_qos_hdr {
    __le16 frame_control, duration_id;
    u8 addr1[ETH_ALEN], addr2[ETH_ALEN], addr3[ETH_ALEN];
    __le16 seq_ctrl, qos_ctrl;
} __packed;
struct ieee80211_tim_ie { u8 dtim_count, dtim_period, bitmap_ctrl; u8 virtual_map[]; } __packed;

#define RTL_FC_IS(name, type, stype) \
static inline bool name(__le16 fc) { return (le16_to_cpu(fc) & 0x00fc) == ((type) | (stype)); }
RTL_FC_IS(ieee80211_is_auth, IEEE80211_FTYPE_MGMT, 0x00B0)
RTL_FC_IS(ieee80211_is_pspoll, IEEE80211_FTYPE_CTL, 0x00A0)
RTL_FC_IS(ieee80211_is_qos_nullfunc, IEEE80211_FTYPE_DATA, 0x00C0)
static inline bool ieee80211_has_pm(__le16 fc) { return le16_to_cpu(fc) & IEEE80211_FCTL_PM; }

static inline u8 *ieee80211_get_DA(struct ieee80211_hdr *h)
{
    return ieee80211_has_tods(h->frame_control) ? h->addr3 : h->addr1;
}
static inline u8 *ieee80211_get_SA(struct ieee80211_hdr *h)
{
    if (ieee80211_has_tods(h->frame_control) && ieee80211_has_fromds(h->frame_control)) return h->addr4;
    return ieee80211_has_fromds(h->frame_control) ? h->addr3 : h->addr2;
}
static inline u8 ieee80211_get_tid(struct ieee80211_hdr *h)
{
    bool a4 = ieee80211_has_tods(h->frame_control) && ieee80211_has_fromds(h->frame_control);
    return *((u8 *)h + (a4 ? 30 : 24)) & IEEE80211_QOS_CTL_TID_MASK;
}
static inline bool _ieee80211_is_robust_mgmt_frame(struct ieee80211_hdr *h)
{
    u16 st = le16_to_cpu(h->frame_control) & 0x00fc;
    if (st == IEEE80211_STYPE_DISASSOC || st == 0x00C0 /* deauth */) return true;
    if (st != IEEE80211_STYPE_ACTION) return false;
    if (ieee80211_has_protected(h->frame_control)) return true;
    u8 cat = *((u8 *)h + 24);
    /* public, HT, self-protected, vendor-specific are not robust */
    return cat != 4 && cat != WLAN_CATEGORY_HT && cat != 15 && cat != 127;
}
static inline bool ieee80211_check_tim(const struct ieee80211_tim_ie *tim, u8 len, u16 aid)
{
    if (len < sizeof(*tim)) return false;
    aid &= 0x3fff;
    u8 idx = aid / 8, n1 = tim->bitmap_ctrl & 0xfe, n2 = len + n1 - 4;
    return idx >= n1 && idx <= n2 && (tim->virtual_map[idx - n1] & (1 << (aid & 7)));
}

/* ---- rates ---- */
static inline void ieee80211_rate_set_vht(struct ieee80211_tx_rate *r, u8 mcs, u8 nss)
{
    r->idx = ((nss - 1) << 4) | (mcs & 0xF);
}
static inline u8 ieee80211_rate_get_vht_mcs(const struct ieee80211_tx_rate *r) { return r->idx & 0xF; }
static inline u8 ieee80211_rate_get_vht_nss(const struct ieee80211_tx_rate *r) { return ((u8)r->idx >> 4) + 1; }
static inline struct ieee80211_rate *ieee80211_get_tx_rate(const struct ieee80211_hw *hw,
                                                           const struct ieee80211_tx_info *c)
{
    if (c->control.rates[0].idx < 0) return NULL;
    return &hw->wiphy->bands[c->band]->bitrates[c->control.rates[0].idx];
}
static inline enum nl80211_channel_type cfg80211_get_chandef_type(const struct cfg80211_chan_def *d)
{
    switch (d->width) {
    case NL80211_CHAN_WIDTH_20: return NL80211_CHAN_HT20;
    case NL80211_CHAN_WIDTH_40:
        return d->center_freq1 > d->chan->center_freq ? NL80211_CHAN_HT40PLUS : NL80211_CHAN_HT40MINUS;
    default: return NL80211_CHAN_NO_HT;
    }
}

struct ieee80211_tx_rate_control {
    struct ieee80211_hw *hw;
    struct ieee80211_supported_band *sband;
    struct ieee80211_bss_conf *bss_conf;
    struct sk_buff *skb;
    struct ieee80211_tx_rate reported_rate;
    bool rts, short_preamble;
    u32 rate_idx_mask;
    u8 *rate_idx_mcs_mask;
    bool bss;
};
struct rate_control_ops {
    const char *name;
    void *(*alloc)(struct ieee80211_hw *hw);
    void (*free)(void *priv);
    void *(*alloc_sta)(void *priv, struct ieee80211_sta *sta, gfp_t gfp);
    void (*rate_init)(void *priv, struct ieee80211_supported_band *sband,
                      struct cfg80211_chan_def *chandef, struct ieee80211_sta *sta, void *priv_sta);
    void (*rate_update)(void *priv, struct ieee80211_supported_band *sband,
                        struct cfg80211_chan_def *chandef, struct ieee80211_sta *sta,
                        void *priv_sta, u32 changed);
    void (*free_sta)(void *priv, struct ieee80211_sta *sta, void *priv_sta);
    void (*tx_status)(void *priv, struct ieee80211_supported_band *sband,
                      struct ieee80211_sta *sta, void *priv_sta, struct sk_buff *skb);
    void (*get_rate)(void *priv, struct ieee80211_sta *sta, void *priv_sta,
                     struct ieee80211_tx_rate_control *txrc);
};
int ieee80211_rate_control_register(const struct rate_control_ops *ops);
void ieee80211_rate_control_unregister(const struct rate_control_ops *ops);

/* ---- mac80211 / cfg80211 services with no macOS counterpart (station mode only) ---- */
#define ieee80211_beacon_get(hw, vif, link) ((struct sk_buff *)NULL)
static inline void ieee80211_handle_wake_tx_queue(struct ieee80211_hw *hw, struct ieee80211_txq *txq) {}
struct cfg80211_bss;
#define IEEE80211_BSS_TYPE_ESS 0
#define IEEE80211_PRIVACY_OFF 1
#define cfg80211_get_bss(...) ((struct cfg80211_bss *)NULL)
#define cfg80211_unlink_bss(w, b) do { (void)(b); } while (0)
#define cfg80211_put_bss(w, b) do { (void)(b); } while (0)
#define WIPHY_FLAG_IBSS_RSN (1 << 8)
#define WIPHY_FLAG_HAS_REMAIN_ON_CHANNEL (1 << 21)
#define wiphy_name(w) "rtl8192ee"
#define wiphy_rfkill_set_hw_state(w, blocked) do { (void)(blocked); } while (0)
#define wiphy_rfkill_start_polling(w) do {} while (0)
#define wiphy_rfkill_stop_polling(w) do {} while (0)

/* ---- regulatory ---- */
#define REGULATORY_CUSTOM_REG (1 << 0)
#define REGULATORY_DISABLE_BEACON_HINTS (1 << 4)
#define NL80211_RRF_NO_OFDM (1 << 0)
#define NL80211_RRF_DFS (1 << 4)
#define NL80211_RRF_NO_IR (1 << 7)
#define NL80211_RRF_PASSIVE_SCAN NL80211_RRF_NO_IR
#define NL80211_RRF_NO_IBSS NL80211_RRF_NO_IR
#ifndef MHZ_TO_KHZ
#define MHZ_TO_KHZ(f) ((f) * 1000)
#endif
struct ieee80211_reg_rule {
    struct { u32 start_freq_khz, end_freq_khz, max_bandwidth_khz; } freq_range;
    struct { u32 max_antenna_gain, max_eirp; } power_rule;   /* mBi, mBm */
    u32 flags;
};
struct ieee80211_regdomain { u32 n_reg_rules; char alpha2[3]; struct ieee80211_reg_rule reg_rules[]; };
#define REG_RULE(start, end, bw, gain, eirp, fl) { \
    .freq_range = { MHZ_TO_KHZ(start), MHZ_TO_KHZ(end), MHZ_TO_KHZ(bw) }, \
    .power_rule = { (gain) * 100, (eirp) * 100 }, .flags = (fl) }
const struct ieee80211_reg_rule *freq_reg_info(struct wiphy *wiphy, u32 center_freq_khz);
void wiphy_apply_custom_regulatory(struct wiphy *wiphy, const struct ieee80211_regdomain *regd);

#endif

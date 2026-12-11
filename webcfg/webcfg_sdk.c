/*
 * webcfg_sdk.c - platform layer of the web configurator for the Taixin
 * TXW8301 (TXW4002A) "WNB" Ethernet bridge firmware, hgSDK v1.6.4.3.
 *
 * Layout facts below were read from the DWARF info of the official
 * hgSDK-v1.6.4.3-38054-wnb ELF; the static assertions make the build fail
 * if headers and the binary library ever disagree.
 */
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include "sys_config.h"
#include "typesdef.h"
#include "list.h"
#include "dev.h"
#include "devid.h"
#include "osal/string.h"
#include "osal/semaphore.h"
#include "osal/mutex.h"
#include "osal/irq.h"
#include "osal/task.h"
#include "osal/sleep.h"
#include "osal/timer.h"
#include "lib/common.h"
#include "lib/syscfg.h"
#include "lib/skb/skb.h"
#include "lib/skb/skb_list.h"
#include "lib/mmpool.h"
#include "lib/mac_bus.h"
#include "lib/lmac/lmac.h"
#include "lib/wnb/libwnb.h"
#include "webcfg_int.h"

/* ---- provided by the (patched) project / SDK files ------------------------ */
extern struct wnb_config wnbcfg;                          /* main.c       */
extern int32 gmac_bus_raw_send(const uint8 *buf, int32 len);   /* gmac_bus.c */
extern int32 gmac_bus_inject(const uint8 *buf, int32 len);     /* gmac_bus.c */
extern void *gmac_bus_priv(void);                              /* gmac_bus.c */
extern void hgprintf(const char *fmt, ...);
extern void mcu_reset(void);
extern int32 tsensor_meas(uint8 sensor_idx);

/* ---- layout checks (values from the official ELF debug info) -------------- */
#define WC_ASSERT(c, m) _Static_assert(c, m)
WC_ASSERT(sizeof(struct wnb_config) == 0x28c, "wnb_config size differs from libtxw4002a");
WC_ASSERT(sizeof(struct sys_config) == 0x34c, "sys_config size differs from stock firmware");
WC_ASSERT(sizeof(struct wireless_nb) == 0x4c8, "wireless_nb size differs from libtxw4002a");
WC_ASSERT(offsetof(struct wireless_nb, cfg) == 0x04, "wireless_nb.cfg");
WC_ASSERT(offsetof(struct wireless_nb, stas) == 0x08, "wireless_nb.stas");
WC_ASSERT(offsetof(struct wireless_nb, bus) == 0x174, "wireless_nb.bus");
WC_ASSERT(offsetof(struct wireless_nb, sta_num) == 0x304, "wireless_nb.sta_num");
WC_ASSERT(offsetof(struct wireless_nb, curr_freq) == 0x30e, "wireless_nb.curr_freq");
WC_ASSERT(offsetof(struct wireless_nb, rssi) == 0x317, "wireless_nb.rssi");
WC_ASSERT(offsetof(struct wireless_nb, evm) == 0x318, "wireless_nb.evm");
WC_ASSERT(offsetof(struct wireless_nb, statistic) == 0x36c, "wireless_nb.statistic");
WC_ASSERT(sizeof(struct wnb_sta) == 0x120, "wnb_sta size");
WC_ASSERT(offsetof(struct wnb_sta, sta) == 0x04, "wnb_sta.sta");
WC_ASSERT(offsetof(struct wnb_sta, aid) == 0x09, "wnb_sta.aid");
WC_ASSERT(offsetof(struct wnb_sta, last_rx) == 0x0c, "wnb_sta.last_rx");
WC_ASSERT(offsetof(struct wnb_sta, rssi) == 0x18, "wnb_sta.rssi");
WC_ASSERT(offsetof(struct wnb_sta, ipaddr) == 0x1c, "wnb_sta.ipaddr");
WC_ASSERT(sizeof(struct wnb_sta_info) == 0x28, "wnb_sta_info size");
WC_ASSERT(offsetof(struct wnb_config, ssid) == 0x28, "wnb_config.ssid");
WC_ASSERT(offsetof(struct wnb_config, key) == 0x48, "wnb_config.key");
WC_ASSERT(offsetof(struct wnb_config, beacon_int) == 0x1dc, "wnb_config.beacon_int");
WC_ASSERT(offsetof(struct wnb_config, ack_tmo) == 0x1ea, "wnb_config.ack_tmo");
WC_ASSERT(offsetof(struct wnb_config, agg_cnt) == 0x1e1, "wnb_config.agg_cnt");
WC_ASSERT(offsetof(struct wnb_config, country_region) == 0x288, "wnb_config.country_region");
WC_ASSERT(sizeof(struct wc_store) == WC_STORE_SIZE, "wc_store must be 128 bytes");
WC_ASSERT(offsetof(struct wireless_nb, bss_list) == 0x11c, "wireless_nb.bss_list");
WC_ASSERT(offsetof(struct wireless_nb, bss_lock) == 0x124, "wireless_nb.bss_lock");
WC_ASSERT(offsetof(struct wireless_nb, ops) == 0x178, "wireless_nb.ops");
WC_ASSERT(sizeof(struct wnb_bss_info) == 0x4c, "wnb_bss_info size");
WC_ASSERT(offsetof(struct wnb_bss_info, ssid) == 0x08, "wnb_bss_info.ssid");
WC_ASSERT(offsetof(struct wnb_bss_info, bssid) == 0x2a, "wnb_bss_info.bssid");
WC_ASSERT(offsetof(struct wnb_bss_info, signal) == 0x31, "wnb_bss_info.signal");
WC_ASSERT(offsetof(struct wnb_bss_info, freq) == 0x38, "wnb_bss_info.freq");
WC_ASSERT(offsetof(struct wnb_bss_info, bss_bw) == 0x48, "wnb_bss_info.bss_bw");
WC_ASSERT(sizeof(struct hgic_acs_result) == 8, "hgic_acs_result size");
WC_ASSERT(sizeof(struct lmac_ops) == 0x7c, "lmac_ops size");
WC_ASSERT(offsetof(struct lmac_ops, start_acs) == 0x30, "lmac_ops.start_acs");
WC_ASSERT(offsetof(struct lmac_ops, getcfg) == 0x74, "lmac_ops.getcfg");
WC_ASSERT(offsetof(struct wnb_config, mcast_txmcs) == 0x250, "wnb_config.mcast_txmcs");

/* The web settings live in the unused tail of sys_cfgs.wnbcfg[] (832 bytes,
 * of which wnb_config uses 652): saved/restored with the rest of the config. */
#define WC_STORE_OFF (sizeof(sys_cfgs.wnbcfg) - WC_STORE_SIZE)
WC_ASSERT(sizeof(((struct sys_config *)0)->wnbcfg) - WC_STORE_SIZE >= sizeof(struct wnb_config),
          "no room for the web settings in sys_config");

static struct os_semaphore s_sem;
static struct os_task      s_task;
static struct os_mutex     s_cfg_lock;
static volatile uint8      s_cfg_lock_ok;
static uint32              s_rng;

/* ========================================================================== */
uint32_t wc_plat_now_ms(void)
{
    return (uint32_t)os_jiffies_to_msecs(os_jiffies());
}

void wc_plat_log(const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    hgprintf("%s", buf);
}

uint32_t wc_plat_rand(void)
{
    /* xorshift32 stirred with the free running tick counter */
    s_rng ^= os_jiffies() * 2654435761u;
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

void wc_plat_base_mac(uint8_t mac[6])
{
    os_memcpy(mac, wnbcfg.addr, 6);
    if (!s_rng) {
        s_rng = 0x9E3779B9u ^ ((uint32)mac[2] << 24 | (uint32)mac[3] << 16 |
                               (uint32)mac[4] << 8 | mac[5]) ^ os_jiffies();
        if (!s_rng) s_rng = 1;
    }
}

const char *wc_plat_fw_version(void)
{
    return "hgSDK 1.6.4.3-38054 (" __DATE__ ")";
}

int wc_plat_wire_tx(const uint8_t *frame, uint32_t len)
{
    return gmac_bus_raw_send(frame, (int32)len) == RET_OK ? 0 : -1;
}

int wc_plat_air_tx(const uint8_t *frame, uint32_t len)
{
    return gmac_bus_inject(frame, (int32)len) == RET_OK ? 0 : -1;
}

uint32_t wc_plat_irq_save(void)          { return (uint32_t)disable_irq(); }
void     wc_plat_irq_restore(uint32_t f) { enable_irq(f); }
void     wc_plat_wakeup(void)            { os_sema_up(&s_sem); }
void     wc_plat_wait(uint32_t ms)       { os_sema_down(&s_sem, (int32)ms); }

/* ========================================================================== */
/* persistence                                                                */
/* ========================================================================== */
void webcfg_cfg_lock(void)
{
    if (s_cfg_lock_ok) os_mutex_lock(&s_cfg_lock, 3000);   /* never wait forever */
}

void webcfg_cfg_unlock(void)
{
    if (s_cfg_lock_ok) os_mutex_unlock(&s_cfg_lock);
}

/* called by device.c syscfg_save() right before the flash write */
void webcfg_syscfg_presave(void)
{
    webcfg_store_export(sys_cfgs.wnbcfg + WC_STORE_OFF, WC_STORE_SIZE);
}

int wc_plat_store_load(struct wc_store *s)
{
    os_memcpy(s, sys_cfgs.wnbcfg + WC_STORE_OFF, sizeof(*s));
    return 0;                                  /* validity checked by caller */
}

int wc_plat_store_save(const struct wc_store *s)
{
    (void)s;                                   /* g_wc_store is exported     */
    syscfg_save();
    return 0;
}

/* ========================================================================== */
/* radio configuration                                                        */
/* ========================================================================== */
static void cpy_ssid(char *dst, const uint8 *src)
{
    os_memcpy(dst, src, WC_SSID_LEN);
    dst[WC_SSID_LEN] = 0;
}

int wc_plat_radio_get(struct wc_radio *r)
{
    struct wnb_config *c = &wnbcfg;
    os_memset(r, 0, sizeof(*r));
    r->role = c->role;
    r->encrypt = c->encrypt;
    cpy_ssid(r->ssid, c->ssid);
    os_memcpy(r->key, c->key, WC_KEY_LEN);
    cpy_ssid(r->r_ssid, c->r_ssid);
    r->r_encrypt = c->r_encrypt;
    os_memcpy(r->r_key, c->r_key, WC_KEY_LEN);
    r->chan_cnt = c->chan_cnt > WC_MAX_CHAN ? WC_MAX_CHAN : c->chan_cnt;
    for (int i = 0; i < r->chan_cnt; i++) r->chan_list[i] = c->chan_list[i];
    r->freq_start = c->freq_start;
    r->freq_end = c->freq_end;
    r->bss_bw = c->bss_bw;
    r->pri_chan = c->pri_chan;
    r->tx_power = c->tx_power;
    r->tx_mcs = c->tx_mcs;
    r->acs_enable = c->acs_enable;
    r->super_pwr = c->supper_pwr_set;
    r->beacon_int = c->beacon_int;
    r->dtim_period = c->dtim_period;
    r->heartbeat_int = c->heartbeat_int;
    r->ack_tmo = c->ack_tmo;
    r->agg_cnt = c->agg_cnt;
    r->bss_max_idle = c->bss_max_idle;
    r->ap_hide = c->ap_hide;
    r->roaming = c->roaming;
    r->cust_isolation = c->cust_isolation;
    r->max_sta = c->max_sta;
    os_memcpy(r->country, c->country_region, COUNTRY_REGION_LEN);
    r->country[COUNTRY_REGION_LEN] = 0;
    r->only_paired = c->connect_onlypair;
    r->mcast_mcs = c->mcast_txmcs;
    r->mcast_bw = c->mcast_txbw;
    r->mcast_dup = c->mcast_dupcnt;
    r->mcast_clearch = c->mcast_clearch ? 1 : 0;
    r->mcast_to_ucast = c->dis_1v1_m2u ? 0 : 1;
    r->paired_cnt = 0;
    for (int i = 0; i < WNB_STA_COUNT && r->paired_cnt < WC_MAX_STA; i++) {
        if (c->stas[i].paired) os_memcpy(r->paired[r->paired_cnt++], c->stas[i].addr, 6);
    }
    return 0;
}

int wc_plat_radio_set(const struct wc_radio *r)
{
    struct wnb_config *c = &wnbcfg;
    webcfg_cfg_lock();
    c->role = r->role;
    c->encrypt = r->encrypt ? 1 : 0;
    os_memset(c->ssid, 0, WNB_SSID_LEN);
    os_memcpy(c->ssid, r->ssid, os_strlen(r->ssid));
    if (os_memcmp(c->key, r->key, WC_KEY_LEN)) {
        os_memcpy(c->key, r->key, WC_KEY_LEN);
        c->key_set = 1;
    }
    os_memset(c->r_ssid, 0, WNB_SSID_LEN);
    os_memcpy(c->r_ssid, r->r_ssid, os_strlen(r->r_ssid));
    c->r_encrypt = r->r_encrypt ? 1 : 0;
    os_memcpy(c->r_key, r->r_key, WC_KEY_LEN);
    if (r->freq_start && r->freq_end) {
        /* range mode (same as AT+FREQ_RANGE) */
        c->freq_start = r->freq_start;
        c->freq_end = r->freq_end;
    } else {
        /* list mode (same as AT+CHAN_LIST) */
        c->freq_start = 0;
        c->freq_end = 0;
        os_memset(c->chan_list, 0, sizeof(c->chan_list));
        for (int i = 0; i < r->chan_cnt && i < WNB_CHAN_COUNT; i++) c->chan_list[i] = r->chan_list[i];
        c->chan_cnt = r->chan_cnt;
    }
    c->bss_bw = r->bss_bw;
    c->pri_chan = r->pri_chan & 7;
    if (c->pri_chan >= c->bss_bw) c->pri_chan = 0;   /* primary 1 MHz slot inside the channel */
    c->tx_power = r->tx_power & 31;
    c->tx_mcs = r->tx_mcs;
    c->acs_enable = r->acs_enable;
    c->supper_pwr_set = r->super_pwr ? 1 : 0;
    c->beacon_int = r->beacon_int;
    c->dtim_period = r->dtim_period;
    c->heartbeat_int = r->heartbeat_int;
    c->ack_tmo = r->ack_tmo;            /* applied by wnb_init_lmac() at boot */
    c->agg_cnt = r->agg_cnt;            /* idem; 0 leaves the LMAC default */
    c->bss_max_idle = r->bss_max_idle;
    c->ap_hide = r->ap_hide ? 1 : 0;
    c->roaming = r->roaming ? 1 : 0;
    c->cust_isolation = r->cust_isolation ? 1 : 0;
    os_memset(c->country_region, 0, COUNTRY_REGION_LEN);
    os_memcpy(c->country_region, r->country, os_strlen(r->country) > COUNTRY_REGION_LEN ?
              COUNTRY_REGION_LEN : os_strlen(r->country));
    c->connect_onlypair = r->only_paired ? 1 : 0;
    c->mcast_txmcs = r->mcast_mcs;
    c->mcast_txbw = r->mcast_bw;
    c->mcast_dupcnt = r->mcast_dup;
    c->mcast_clearch = r->mcast_clearch ? 1 : 0;
    c->dis_1v1_m2u = r->mcast_to_ucast ? 0 : 1;
    webcfg_cfg_unlock();
    /* wnb_save_cfg -> syscfg_save (takes the lock and exports web settings) */
    return wnb_save_cfg(c, 1) == RET_OK ? 0 : -1;
}

/* ========================================================================== */
/* live status (read-only access to the bridge instance)                      */
/* ========================================================================== */
static struct wireless_nb *wnb_get(void)
{
    struct wireless_nb *wnb = (struct wireless_nb *)gmac_bus_priv();
    /* the bus private pointer is the bridge instance: double check it */
    if (!wnb || wnb->cfg != &wnbcfg || !wnb->stas) return NULL;
    return wnb;
}

/* Per-station rate control state, kept by the LMAC in struct lmac_sta_info.
 * Its header is not self-contained, so the few bytes used here are read at the
 * offsets given by the DWARF data of Taixin's official ELF for this library
 * (v1.6.4.3-38054). The station MAC stored at offset 111 is checked before any
 * use, so a different layout only hides the values. */
struct lmac_sta_info;
struct lmac_sta_info *lmac_sta_get(uint16 aid, uint8 *mac_addr);
void lmac_sta_put(struct lmac_sta_info *sta);
#define LSI_ADDR    111
/* DWARF 2 bit offsets count from the MSB: the first field of each byte is
 * its low nibble (GCC, little endian), checked against a real bridge */
#define LSI_MCS     169     /* recommended_mcs:4 (low), tx_mcs:4 (high)        */
#define LSI_BW      171     /* tx_bw:4 (low), tx_bw_instant:4 (high)           */
#define LSI_SNR     175     /* int8 tx_snr                                     */
#define LSI_RX      178     /* rx_mcs:4 (low), rx_bw:4 (high)                  */

/* widths use the S1G SIG encoding (0 = 2 MHz, 1 = 4, 2 = 8); in a 1 MHz BSS
 * every PPDU is 1 MHz. Returns MHz, 0 if unknown. */
static uint8 lsi_bw_mhz(uint8 v)
{
    if (wnbcfg.bss_bw == 1) return 1;
    return v <= 2 ? (uint8)(2u << v) : 0;
}

static void sta_link_info(struct wc_sta_status *o)
{
    uint8 mac[6];
    os_memcpy(mac, o->mac, 6);
    struct lmac_sta_info *ls = lmac_sta_get(0xffff, mac);
    if (!ls) return;
    const uint8 *b = (const uint8 *)ls;
    if (os_memcmp(b + LSI_ADDR, mac, 6) == 0) {
        o->tx_mcs = b[LSI_MCS] >> 4;
        o->tx_bw  = lsi_bw_mhz(b[LSI_BW] & 0x0f);
        o->rx_mcs = b[LSI_RX] & 0x0f;
        o->rx_bw  = lsi_bw_mhz(b[LSI_RX] >> 4);
        o->snr    = (int8)b[LSI_SNR];
        o->link_ok = 1;
    }
    lmac_sta_put(ls);
}

int wc_plat_status(struct wc_status *st)
{
    struct wireless_nb *wnb = wnb_get();
    struct wnb_config *c = &wnbcfg;
    os_memset(st, 0, sizeof(*st));
    st->role = c->role;
    st->bss_bw = c->bss_bw;
    if (!wnb) return -1;
    st->valid = 1;
    st->state = (uint8_t)wnb->state;
    st->freq = wnb->curr_freq;
    st->rssi = wnb->rssi;
    st->evm = wnb->evm;
    st->sta_num = wnb->sta_num;
    st->tot_tx = wnb->statistic.tot_tx;
    st->tot_rx = wnb->statistic.tot_rx;
    st->tx_err = wnb->statistic.tx_err;
    st->rx_err = wnb->statistic.rx_err;
    st->tx_drop = wnb->statistic.tx_drop;
    st->rx_drop = wnb->statistic.rx_drop;
    st->agg_now = -1;
    if (wnb->ops && wnb->ops->getcfg)
        st->agg_now = (int16_t)wnb->ops->getcfg(wnb->ops, LMAC_GETCFG_AGGCNT, 0, 0);

    uint32 now = os_jiffies();
    int n = 0;
    int max = c->max_sta < WC_MAX_STA ? c->max_sta : WC_MAX_STA;
    for (int i = 0; i < max; i++) {
        struct wnb_sta *s = &wnb->stas[i];
        struct wnb_sta_info *info = s->sta;
        if (!s->connected || !info) continue;
        /* the info pointer must point into the persistent station table */
        if ((uint8 *)info < (uint8 *)&c->stas[0] || (uint8 *)info >= (uint8 *)&c->stas[WNB_STA_COUNT])
            continue;
        struct wc_sta_status *o = &st->sta[n++];
        os_memcpy(o->mac, info->addr, 6);
        o->aid = s->aid;
        o->connected = 1;
        o->rssi = s->rssi;
        o->evm = s->evm;
        o->ip = s->ipaddr;
        o->last_rx_ms = os_jiffies_to_msecs(DIFF_JIFFIES(s->last_rx, now));
        sta_link_info(o);
    }
    st->sta_cnt = (uint8_t)n;
    return 0;
}

int wc_plat_pair(int start)
{
    wnb_pairing(start ? 1 : 0);
    return 0;
}

void wc_plat_reboot(void)
{
    os_sleep_ms(100);
    mcu_reset();
}

void webcfg_factory_reset_now(void)
{
    webcfg_cfg_lock();
    g_wc_store.magic = 0;              /* the web settings are not exported again */
    webcfg_cfg_unlock();
    wc_plat_factory_reset();
}

void wc_plat_factory_reset(void)
{
    syscfg_loaddef();
    os_sleep_ms(100);
    mcu_reset();
}

/* ========================================================================== */
/* v1.1: stations, temperature, survey, noise                                 */
/* ========================================================================== */
int wc_plat_sta_unpair(const uint8_t mac[6])
{
    struct wireless_nb *wnb = wnb_get();
    uint8 m[6];
    if (!wnb) return -1;
    os_memcpy(m, mac, 6);
    /* same call as AT+UNPAIR (saves the config) */
    return wnb_unpair_sta(wnb, m) == RET_OK ? 0 : -1;
}

int wc_plat_sta_disconnect(const uint8_t mac[6])
{
    struct wireless_nb *wnb = wnb_get();
    uint8 m[6];
    if (!wnb) return -1;
    int max = wnbcfg.max_sta < WNB_STA_COUNT ? wnbcfg.max_sta : WNB_STA_COUNT;
    for (int i = 0; i < max; i++) {
        struct wnb_sta *s = &wnb->stas[i];
        if (s->connected && s->sta && os_memcmp(s->sta->addr, mac, 6) == 0) {
            os_memcpy(m, mac, 6);
            wnb_send_disassoc(wnb, m, 0);       /* the station may come back */
            return 0;
        }
    }
    return -1;
}

/* Memory. The firmware runs entirely from SRAM: [SRAM base, __heap_start) is
 * code+data+bss, then the user pool = TDMA + system heap + radio RX buffer +
 * bridge SKB pool (sys_config.h). The heap is the SDK mmpool "sysheap";
 * mmpool_free_state() fills {addr,size} pairs and returns the word count
 * (same call and decoding as sysheap_status()). SKB pool slots are 2048 B. */
extern struct mmpool sysheap;
extern char __heap_start[], __heap_end[];
WC_ASSERT(sizeof(struct mmpool) == 24, "mmpool layout");
WC_ASSERT(offsetof(struct mmpool, free_list) == 8, "mmpool.free_list");
#define WC_SRAM_BASE 0x20000000u
#define WC_SKB_SLOT  2048u

int wc_plat_mem(struct wc_mem *m)
{
    static uint32 st[64];
    uint32 f = 0;
    memset(m, 0, sizeof(*m));
    m->ram_total  = (uint32)__heap_end - WC_SRAM_BASE;
    m->fw_static  = (uint32)__heap_start - WC_SRAM_BASE;
    m->heap_total = sysheap.size;
    int32 n = mmpool_free_state(&sysheap, st, 64);
    for (int32 i = 1; i < n && i < 64; i += 2) f += st[i];
    m->heap_free  = f;
    m->rxbuf      = WIFI_RX_BUFF_SIZE;
    m->skb_total  = ((uint32)SKB_POOL_SIZE / WC_SKB_SLOT) * WC_SKB_SLOT;
    m->skb_free   = (uint32)skbpool_free_count() * WC_SKB_SLOT;
    return 0;
}

int wc_plat_temp(int *celsius)
{
    /* same sensor read as AT+T_SENSOR (lmac_test_temp_sensor_rd_hdl) */
    *celsius = (int)tsensor_meas(0);
    return 0;
}

int wc_plat_scan_start(void)
{
    struct wireless_nb *wnb = wnb_get();
    if (!wnb || wnbcfg.role != WNB_STA_ROLE_SLAVE) return -1;
    wnb_scan(wnb, 2);                           /* as AT+SCAN_AP=2 */
    return 0;
}

int wc_plat_scan_list(struct wc_bss *out, int max)
{
    struct wireless_nb *wnb = wnb_get();
    struct wnb_bss_info *bss;
    int n = 0;
    if (!wnb) return 0;
    if (os_mutex_lock(&wnb->bss_lock, 200)) return 0;
    list_for_each_entry(bss, &wnb->bss_list, list) {
        if (n >= max) break;
        struct wc_bss *o = &out[n++];
        os_memset(o, 0, sizeof(*o));
        os_memcpy(o->ssid, bss->ssid, WC_SSID_LEN);
        o->ssid[WC_SSID_LEN] = 0;
        os_memcpy(o->bssid, bss->bssid, 6);
        o->signal = bss->signal;
        o->encrypt = bss->encrypt;
        o->bss_bw = bss->bss_bw;
        o->freq = bss->freq;
        os_memcpy(o->country, bss->country_region, COUNTRY_REGION_LEN);
        o->country[COUNTRY_REGION_LEN] = 0;
    }
    os_mutex_unlock(&wnb->bss_lock);
    return n;
}

static int acs_entry_ok(const struct hgic_acs_result *a)
{
    return a->freq >= 730000 && a->freq <= 1080000;       /* kHz */
}

int wc_plat_noise(struct wc_noise *out, int max)
{
    /* The library either copies its table into our buffer or stores a
     * pointer to it: handle both, with a buffer much larger than needed. */
    static struct hgic_acs_result buf[64];
    struct wireless_nb *wnb = wnb_get();
    const struct hgic_acs_result *tab = buf;
    int n = 0;
    if (!wnb || !wnb->ops || !wnb->ops->getcfg) return 0;
    os_memset(buf, 0, sizeof(buf));
    wnb->ops->getcfg(wnb->ops, LMAC_GETCFG_ACS_RESULT, (uint32 *)buf, 0);
    if (!acs_entry_ok(&buf[0])) {
        uint32 ptr = *(uint32 *)buf;
        if (ptr >= 0x20000000u && ptr < 0x200b0000u && (ptr & 3) == 0)
            tab = (const struct hgic_acs_result *)ptr;
        else
            return 0;
    }
    for (int i = 0; i < WC_MAX_NOISE && n < max; i++) {
        if (!acs_entry_ok(&tab[i])) break;
        out[n].freq = (uint16_t)(tab[i].freq / 100);       /* kHz -> x10 MHz */
        out[n].min = tab[i].min;
        out[n].avg = tab[i].avg;
        out[n].max = tab[i].max;
        n++;
    }
    return n;
}

int wc_plat_acs_start(void)
{
    struct wireless_nb *wnb = wnb_get();
    if (!wnb || !wnb->ops || !wnb->ops->start_acs) return -1;
    wnb->ops->start_acs(wnb->ops, 1, 500);
    return 0;
}

/* ========================================================================== */
/* start-up                                                                   */
/* ========================================================================== */
void webcfg_sdk_init_lock(void)
{
    if (!s_cfg_lock_ok) {
        os_mutex_init(&s_cfg_lock);
        s_cfg_lock_ok = 1;
    }
}

void webcfg_start(void)
{
    if (!webcfg_boot_guard()) return;
    os_sema_init(&s_sem, 0);
    wc_core_init();
    OS_TASK_INIT("webcfg", &s_task, wc_core_task, 0, OS_TASK_PRIORITY_BELOW_NORMAL, 4096);
}

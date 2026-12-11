/*
 * webcfg_plat.h - interface between the portable web configurator core and
 * the platform it runs on.
 *
 *   target : webcfg_sdk.c  (Taixin TXW8301 WNB bridge firmware)
 *   host   : hostsim/plat_host.c (Linux TAP test bench)
 *
 * The core (webcfg_core.c, webcfg_http.c, webcfg_api.c) only talks to the
 * platform through these functions and data structures.
 */
#ifndef WEBCFG_PLAT_H
#define WEBCFG_PLAT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WC_MAX_STA        8
#define WC_MAX_CHAN       16
#define WC_SSID_LEN       32
#define WC_KEY_LEN        32
#define WC_NAME_LEN       24

/* ---- persistent settings owned by the web configurator (128 bytes) ------- */
#define WC_STORE_MAGIC    0x47464357u   /* "WCFG" little endian */
#define WC_STORE_VERSION  1
#define WC_STORE_SIZE     128

enum { WC_IP_DHCP = 0, WC_IP_STATIC = 1 };

struct wc_store {
    uint32_t magic;
    uint8_t  version;
    uint8_t  ip_mode;            /* WC_IP_DHCP / WC_IP_STATIC                 */
    uint8_t  role_lock;          /* 1 = role from config, ignore role pin     */
    uint8_t  pw_set;             /* 1 = password changed from default         */
    uint8_t  ip[4], mask[4], gw[4];          /* static addressing             */
    uint8_t  fb_ip[4], fb_mask[4];           /* used when DHCP gets no lease  */
    uint8_t  pw_salt[8];
    uint8_t  pw_hash[32];        /* SHA-256(salt || password)                 */
    char     name[WC_NAME_LEN];  /* node name, also DHCP hostname             */
    uint8_t  boot_try;           /* boots that did not reach 30 s (safe mode)  */
    uint8_t  dns[4];             /* 0.0.0.0 = automatic (DHCP, else gateway)   */
    uint8_t  key_mode;           /* pair button: WEBCFG_KEY_PAIR_RESET/_RESET/_OFF */
    uint8_t  rsv[WC_STORE_SIZE - 98 - 2];
    uint16_t crc;                /* CRC16/MODBUS over all previous bytes      */
};

/* ---- radio configuration (mirror of the Taixin wnb_config fields) -------- */
enum { WC_ROLE_STA = 0, WC_ROLE_AP = 1, WC_ROLE_GROUP = 2, WC_ROLE_REPEATER = 3 };

struct wc_radio {
    uint8_t  role;
    uint8_t  encrypt;                    /* 1 = WPA-PSK (Taixin)            */
    char     ssid[WC_SSID_LEN + 1];
    uint8_t  key[WC_KEY_LEN];            /* raw 256-bit PSK (AT+PSK hex)    */
    char     r_ssid[WC_SSID_LEN + 1];    /* repeater: upstream AP           */
    uint8_t  r_encrypt;
    uint8_t  r_key[WC_KEY_LEN];
    uint16_t chan_list[WC_MAX_CHAN];     /* centre freq x10 (8660=866.0MHz) */
    uint8_t  chan_cnt;
    uint16_t freq_start, freq_end;       /* range mode when both non-zero   */
    uint8_t  bss_bw;                     /* 1/2/4/8 MHz                     */
    uint8_t  pri_chan;
    uint8_t  tx_power;                   /* dBm                             */
    uint8_t  tx_mcs;                     /* 0xFF = auto                     */
    uint8_t  acs_enable;
    uint8_t  super_pwr;
    uint16_t beacon_int;                 /* TU                              */
    uint16_t dtim_period;
    uint16_t heartbeat_int;              /* ms                              */
    uint16_t ack_tmo;                    /* extra ACK timeout, us (AT+ACKTMO) */
    uint8_t  agg_cnt;                    /* frames per aggregate, 0 = radio default */
    uint16_t bss_max_idle;               /* s                               */
    uint8_t  ap_hide;
    uint8_t  roaming;
    uint8_t  cust_isolation;
    uint8_t  max_sta;                    /* read only (build time)          */
    char     country[5];
    uint8_t  only_paired;                /* AP accepts paired stations only */
    /* multicast (IPTV...) */
    uint8_t  mcast_mcs;                  /* 0-7, 10, 0xFF = default         */
    uint8_t  mcast_bw;                   /* 0 = BSS width, 1/2/4/8 MHz      */
    uint8_t  mcast_dup;                  /* extra copies of each frame      */
    uint8_t  mcast_clearch;              /* wait for a clear channel        */
    uint8_t  mcast_to_ucast;             /* 1 = convert to unicast (1 STA)  */
    /* paired stations (read only, managed with wc_plat_sta_unpair) */
    uint8_t  paired_cnt;
    uint8_t  paired[WC_MAX_STA][6];
};

/* ---- site survey / noise ---------------------------------------------------- */
#define WC_MAX_BSS   16
#define WC_MAX_NOISE 16

struct wc_bss {
    char     ssid[WC_SSID_LEN + 1];
    uint8_t  bssid[6];
    int8_t   signal;
    uint8_t  encrypt;
    uint8_t  bss_bw;
    uint16_t freq;                       /* x10 MHz                         */
    char     country[5];
};

struct wc_noise {
    uint16_t freq;                       /* x10 MHz                         */
    int8_t   min, avg, max;              /* background RSSI, dBm            */
};

/* ---- live status --------------------------------------------------------- */
struct wc_sta_status {
    uint8_t  mac[6];
    uint8_t  aid;
    uint8_t  connected;
    int8_t   rssi;
    int8_t   evm;
    uint32_t ip;                         /* network order, 0 if unknown     */
    uint32_t last_rx_ms;                 /* ms since last frame             */
    uint8_t  link_ok;                    /* fields below are valid          */
    uint8_t  tx_mcs, tx_bw;              /* rate control: our TX to it      */
    uint8_t  rx_mcs, rx_bw;              /* last frames received from it    */
    int8_t   snr;                        /* dB, as seen by the rate control */
};

struct wc_status {
    uint8_t  valid;                      /* bridge instance found           */
    uint8_t  role;
    uint8_t  state;                      /* wnb_state                       */
    uint8_t  bss_bw;
    uint16_t freq;                       /* x10 MHz                         */
    int8_t   rssi, evm;
    uint8_t  sta_num;
    uint8_t  sta_cnt;
    struct wc_sta_status sta[WC_MAX_STA];
    uint32_t tot_tx, tot_rx, tx_err, rx_err, tx_drop, rx_drop;
    int16_t  agg_now;                    /* aggregation in use, -1 unknown  */
};

/* ---- platform services --------------------------------------------------- */
uint32_t    wc_plat_now_ms(void);
void        wc_plat_log(const char *fmt, ...);
uint32_t    wc_plat_rand(void);
void        wc_plat_base_mac(uint8_t mac[6]);
const char *wc_plat_fw_version(void);

/* frames produced by the web stack */
int  wc_plat_wire_tx(const uint8_t *frame, uint32_t len);   /* to the cable  */
int  wc_plat_air_tx(const uint8_t *frame, uint32_t len);    /* into bridge   */

/* task synchronisation (one producer side may be an interrupt) */
uint32_t wc_plat_irq_save(void);
void     wc_plat_irq_restore(uint32_t flags);
void     wc_plat_wakeup(void);                 /* ISR safe                   */
void     wc_plat_wait(uint32_t timeout_ms);    /* block the webcfg task      */

/* persistence & radio */
int  wc_plat_store_load(struct wc_store *s);   /* 0 = ok, <0 = none/invalid  */
int  wc_plat_store_save(const struct wc_store *s);
int  wc_plat_radio_get(struct wc_radio *r);
int  wc_plat_radio_set(const struct wc_radio *r);  /* saved, applied at boot */
int  wc_plat_status(struct wc_status *st);
int  wc_plat_pair(int start);
int  wc_plat_sta_unpair(const uint8_t mac[6]);
int  wc_plat_sta_disconnect(const uint8_t mac[6]);
int  wc_plat_temp(int *celsius);               /* 0 = ok                    */
struct wc_mem {                                /* all in bytes, 0 = unknown */
    uint32_t ram_total;     /* SRAM used by firmware + pools                */
    uint32_t fw_static;     /* code + data + bss                            */
    uint32_t heap_total, heap_free;            /* system heap (malloc)      */
    uint32_t rxbuf;         /* radio RX buffer (fixed)                      */
    uint32_t skb_total, skb_free;              /* bridge packet pool        */
};
int  wc_plat_mem(struct wc_mem *m);            /* 0 = ok                    */
int  wc_plat_scan_start(void);                 /* station role only         */
int  wc_plat_scan_list(struct wc_bss *out, int max);
int  wc_plat_noise(struct wc_noise *out, int max);  /* last ACS results     */
int  wc_plat_acs_start(void);                  /* new measurement (retunes) */
void wc_plat_reboot(void);
void wc_plat_factory_reset(void);              /* wipe everything + reboot   */

#ifdef __cplusplus
}
#endif

#endif /* WEBCFG_PLAT_H */

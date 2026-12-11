/*
 * webcfg_int.h - internal declarations shared by the core modules.
 */
#ifndef WEBCFG_INT_H
#define WEBCFG_INT_H

#include <stdint.h>
#include "webcfg.h"
#include "webcfg_plat.h"
#include "webcfg_util.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- core state (webcfg_core.c) ----------------------------------------- */
struct wc_netinfo {
    uint8_t mac[6];          /* MAC of the web interface (locally administered) */
    uint8_t base_mac[6];     /* radio / device MAC                              */
    uint8_t ip[4], mask[4], gw[4];
    uint8_t dhcp_bound;
    uint8_t fallback;        /* fallback address in use                         */
    uint32_t uptime_s;
};

extern struct wc_store g_wc_store;

void wc_core_netinfo(struct wc_netinfo *ni);
int  wc_core_store_commit(void);            /* recompute CRC + persist        */
void wc_core_schedule_reboot(uint32_t delay_ms);
void wc_core_schedule_factory(uint32_t delay_ms);
void wc_core_schedule_net_apply(uint32_t delay_ms);
void wc_core_disc_refresh(void);            /* ask every node to announce     */
void wc_core_task(void *arg);               /* never returns                  */
void wc_core_init(void);                    /* called once before the task    */

/* discovered nodes */
#define WC_MAX_NODES 12
struct wc_node {
    uint8_t  mac[6];
    uint8_t  ip[4];
    uint8_t  role;
    uint8_t  sta;
    uint16_t freq;
    char     name[WC_NAME_LEN];
    char     ver[12];
    uint32_t seen_ms;
    uint8_t  self;
};
int wc_core_nodes(struct wc_node *out, int max);
int wc_core_node_known(const uint8_t ip[4]);     /* discovered peer (not self) */

/* link history: one sample every WC_HIST_MS, WC_HIST_N samples (15 min) */
#define WC_HIST_N    180
#define WC_HIST_MS   5000u
#define WC_NO_DATA   (-128)
struct wc_hist {
    int8_t   rssi, evm, temp;    /* WC_NO_DATA when unknown                 */
    uint8_t  sta;                /* associated stations                     */
    uint16_t tx, rx;             /* frames per second                       */
};
int  wc_core_history(struct wc_hist *out, int max);   /* oldest first       */
/* network diagnostics (webcfg_diag.c) */
#define WC_DIAG_IDLE    0
#define WC_DIAG_RESOLVE 1
#define WC_DIAG_RUN     2
#define WC_DIAG_DONE    3
#define WC_DIAG_ERROR   4
#define WC_DIAG_PING    1
#define WC_DIAG_TRACE   2
#define WC_DIAG_MAX_RES 30
struct wc_diag_res {
    uint16_t n;              /* ping: sequence / traceroute: hop          */
    uint8_t  ip[4];          /* who answered (0.0.0.0 = timeout)          */
    int16_t  ms;             /* -1 = no answer                            */
    uint8_t  ttl;            /* TTL of the answer                         */
    uint8_t  reached;        /* traceroute: destination reached           */
    uint8_t  unreach;        /* ICMP unreachable code + 1, 0 = none       */
};
struct wc_diag {
    uint8_t  state, type;
    char     host[64];
    uint8_t  ip[4];
    uint16_t count, size, interval, done, sent, recv, min, max;
    uint32_t sum;
    char     err[20];
    uint8_t  nres;
    struct wc_diag_res res[WC_DIAG_MAX_RES];
};
int  wc_diag_init(void);
int  wc_diag_start(uint8_t type, const char *host, uint16_t count, uint16_t size, uint16_t interval_ms);
void wc_diag_stop(void);
void wc_diag_poll(void);
const struct wc_diag *wc_diag_state(void);
void wc_diag_dns_server(uint8_t out[4]);      /* DNS server in use      */

int  wc_core_temp(int *celsius);
/* seconds since this station (or, in station role, the AP) connected; -1 unknown */
int32_t wc_core_sta_uptime(const uint8_t mac[6]);                      /* cached, 0 = ok     */
/* memory: current values + lowest free seen since boot (sampled every 1 s) */
int  wc_core_mem(struct wc_mem *cur, uint32_t *heap_min_free, uint32_t *skb_min_free);

/* ---- group configuration client (webcfg_client.c) ------------------------ */
#define WC_GROUP_MAX 12
struct wc_group_res {
    uint8_t ip[4];
    int16_t code;                /* 0 pending, 1 running, HTTP code, <0 error */
};
int  wc_client_start(const uint8_t (*ips)[4], int n, const char *auth,
                     const char *body, uint32_t blen);
int  wc_client_status(struct wc_group_res *out, int max, int *busy);
void wc_client_poll(void);

/* ---- password (webcfg_api.c) --------------------------------------------- */
int  wc_auth_check(const char *user, const char *pass);
void wc_auth_set(const char *pass);

/* ---- HTTP (webcfg_http.c) ---------------------------------------------------- */
int  wc_http_init(void);
void wc_http_poll(void);                    /* timeouts, called by the task   */

/* ---- API (webcfg_api.c) ------------------------------------------------------ */
/* returns HTTP status; JSON written into out */
int  wc_api_handle(const char *method, const char *path,
                   const char *body, uint32_t blen, wc_jw *out,
                   const char *auth);    /* raw Authorization header value */

/* ---- embedded UI (webcfg_www.c, generated) ----------------------------------- */
extern const uint8_t  wc_www_index_gz[];
extern const uint32_t wc_www_index_gz_len;
extern const char     wc_www_index_etag[];

#ifdef __cplusplus
}
#endif

#endif /* WEBCFG_INT_H */

/*
 * webcfg_core.c - web configurator core: frame queue, lwIP network
 * interface glued to both sides of the HaLow bridge, addressing (DHCP with
 * fallback / static), node discovery and deferred actions.
 *
 * Threading model
 *   - webcfg_frame_from_wire/air() run in the Ethernet driver / bridge
 *     contexts (possibly an interrupt). They only filter and copy frames into
 *     a small ring buffer, then wake the webcfg task.
 *   - Everything else (lwIP, HTTP, API) runs in the single webcfg task.
 */
#include <string.h>
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/etharp.h"
#include "lwip/dhcp.h"
#include "lwip/udp.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "webcfg_int.h"

/* ========================================================================== */
/* configuration                                                              */
/* ========================================================================== */
#define WC_RING_SLOTS        4
#define WC_FRAME_MAX         1522
#define WC_DHCP_FALLBACK_MS  20000u
#define WC_ANNOUNCE_MS       10000u
#define WC_NODE_TTL_MS       35000u
#define WC_SIDES_MAX         16

enum { SIDE_WIRE = 0, SIDE_AIR = 1 };

/* ========================================================================== */
/* state                                                                      */
/* ========================================================================== */
struct wc_store g_wc_store;

static volatile uint8_t  s_ready;
static uint8_t           s_mac[6];        /* web interface MAC   */
static uint8_t           s_base_mac[6];   /* device MAC          */
static volatile uint32_t s_ip_be;         /* current IPv4 (network order), for the filter */

struct wc_slot {
    volatile uint8_t ready;
    uint8_t  side;
    uint16_t len;
    uint8_t  data[WC_FRAME_MAX];
};
static struct wc_slot    s_ring[WC_RING_SLOTS];
static volatile uint8_t  s_head;          /* next slot to reserve (producers) */
static volatile uint8_t  s_tail;          /* next slot to consume (task)      */
static volatile uint32_t s_drops;

struct wc_side { uint8_t mac[6]; uint8_t side; uint32_t t; };
static struct wc_side    s_sides[WC_SIDES_MAX];

static struct netif      s_nif;
static uint8_t           s_txbuf[WC_FRAME_MAX];
static struct udp_pcb   *s_disc_pcb;      /* port DISC_PORT: requests         */
static struct udp_pcb   *s_reply_pcb;     /* port DISC_REPLY: announcements   */
static struct wc_node    s_nodes[WC_MAX_NODES];

static uint32_t s_dhcp_t0;
static uint8_t  s_fallback;
static uint32_t s_uptime_s, s_uptime_ms_acc, s_last_ms;
static uint32_t s_last_announce;
static uint8_t  s_announce_now;

static uint32_t s_reboot_at;   static uint8_t s_reboot_pending;
static uint32_t s_factory_at;  static uint8_t s_factory_pending;
static uint32_t s_netapply_at; static uint8_t s_netapply_pending;

static char     s_hostname[WC_NAME_LEN + 1];

static struct wc_hist s_hist[WC_HIST_N];
static uint16_t s_hist_head, s_hist_cnt;
static uint32_t s_hist_last, s_hist_tx, s_hist_rx;
static int      s_temp = WC_NO_DATA;
static uint32_t s_temp_last;
static uint8_t  s_temp_ok;

/* ========================================================================== */
/* lwIP platform hooks                                                        */
/* ========================================================================== */
u32_t sys_now(void)
{
    return wc_plat_now_ms();
}

unsigned int webcfg_rand(void)
{
    return wc_plat_rand();
}

/* Taixin's ethernet.c calls this hook; we never consume frames there. */
int32 lwip_netif_hook_inputdata(struct netif *nif, uint8 *data, uint32 len)
{
    (void)nif; (void)data; (void)len;
    return -1;
}

/* ========================================================================== */
/* persistent store                                                           */
/* ========================================================================== */
static void store_defaults(struct wc_store *s)
{
    static const char hx[] = "0123456789abcdef";
    memset(s, 0, sizeof(*s));
    s->magic = WC_STORE_MAGIC;
    s->version = WC_STORE_VERSION;
    s->ip_mode = WC_IP_DHCP;
    s->role_lock = 0;
    s->pw_set = 0;
    /* static defaults: 192.168.1.20/24 */
    s->ip[0] = 192; s->ip[1] = 168; s->ip[2] = 1; s->ip[3] = 20;
    s->mask[0] = 255; s->mask[1] = 255; s->mask[2] = 255; s->mask[3] = 0;
    s->gw[0] = 192; s->gw[1] = 168; s->gw[2] = 1; s->gw[3] = 1;
    /* fallback: 192.168.200.(20 + mac%200)/24 - unique enough per node */
    s->fb_ip[0] = 192; s->fb_ip[1] = 168; s->fb_ip[2] = 200;
    s->fb_ip[3] = (uint8_t)(20 + (s_base_mac[5] % 200));
    s->fb_mask[0] = 255; s->fb_mask[1] = 255; s->fb_mask[2] = 255; s->fb_mask[3] = 0;
    for (int i = 0; i < 8; i++) s->pw_salt[i] = (uint8_t)wc_plat_rand();
    memcpy(s->name, "halow-", 6);
    for (int i = 0; i < 3; i++) {
        s->name[6 + 2 * i]     = hx[s_base_mac[3 + i] >> 4];
        s->name[6 + 2 * i + 1] = hx[s_base_mac[3 + i] & 15];
    }
    s->name[12] = 0;
}

static int store_valid(const struct wc_store *s)
{
    if (s->magic != WC_STORE_MAGIC || s->version != WC_STORE_VERSION) return 0;
    if (wc_crc16(s, sizeof(*s) - 2) != s->crc) return 0;
    if (s->ip_mode > WC_IP_STATIC) return 0;
    return 1;
}

int wc_core_store_commit(void)
{
    g_wc_store.name[WC_NAME_LEN - 1] = 0;
    g_wc_store.crc = wc_crc16(&g_wc_store, sizeof(g_wc_store) - 2);
    return wc_plat_store_save(&g_wc_store);
}

void webcfg_store_export(uint8_t *dst, uint32_t size)
{
    if (!dst || size < sizeof(g_wc_store) || g_wc_store.magic != WC_STORE_MAGIC) return;
    g_wc_store.crc = wc_crc16(&g_wc_store, sizeof(g_wc_store) - 2);
    memcpy(dst, &g_wc_store, sizeof(g_wc_store));
}

void webcfg_store_import(const uint8_t *src, uint32_t size)
{
    struct wc_store tmp;
    if (!src || size < sizeof(tmp)) return;
    memcpy(&tmp, src, sizeof(tmp));
    if (store_valid(&tmp)) g_wc_store = tmp;
}

/* ========================================================================== */
/* early init (before the radio starts)                                       */
/* ========================================================================== */
void webcfg_early_init(void)
{
    wc_plat_base_mac(s_base_mac);
    /* Web interface MAC: locally administered variant of the device MAC so it
     * can never collide with the radio address handled by the bridge. */
    memcpy(s_mac, s_base_mac, 6);
    s_mac[0] = (uint8_t)((s_mac[0] | 0x02) & 0xFE);
    s_mac[5] ^= 0x5A;

    struct wc_store tmp;
    if (wc_plat_store_load(&tmp) == 0 && store_valid(&tmp)) {
        g_wc_store = tmp;
    } else {
        store_defaults(&g_wc_store);
        wc_plat_log("webcfg: no saved web settings, using defaults\r\n");
    }
}

int webcfg_boot_guard(void)
{
    if (g_wc_store.magic != WC_STORE_MAGIC) return 1;
    if (g_wc_store.boot_try >= WEBCFG_SAFE_TRIES) {
        wc_plat_log("webcfg: %d failed starts in a row -> SAFE MODE, web server not started "
                    "this time (bridge and OTA update still work)\r\n", g_wc_store.boot_try);
        g_wc_store.boot_try = 0;           /* try again on the next boot */
        wc_core_store_commit();
        return 0;
    }
    g_wc_store.boot_try++;
    wc_core_store_commit();
    return 1;
}

int webcfg_pair_key_mode(void)
{
    if (g_wc_store.magic != WC_STORE_MAGIC || g_wc_store.key_mode > WEBCFG_KEY_OFF) return WEBCFG_KEY_PAIR_RESET;
    return g_wc_store.key_mode;
}

int webcfg_role_locked(void)
{
    return g_wc_store.magic == WC_STORE_MAGIC && g_wc_store.role_lock;
}

/* ========================================================================== */
/* frame interception (driver / bridge context, may be ISR)                   */
/* ========================================================================== */
static int mac_eq(const uint8_t *a, const uint8_t *b)
{
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] &&
           a[3] == b[3] && a[4] == b[4] && a[5] == b[5];
}

/* 0: not for us, 1: copy (broadcast of interest), 2: ours (consume) */
static int classify(const uint8_t *f, uint32_t len)
{
    if (len < 14 || len > WC_FRAME_MAX) return 0;
    if (mac_eq(f, s_mac)) return 2;
    if ((f[0] & f[1] & f[2] & f[3] & f[4] & f[5]) != 0xFF) return 0;

    uint16_t type = (uint16_t)((f[12] << 8) | f[13]);
    if (type == 0x0806) {                      /* ARP: request for our IP   */
        uint32_t ip = s_ip_be;
        if (len >= 42 && ip != 0 && memcmp(f + 38, (const void *)&ip, 4) == 0) return 1;
        return 0;
    }
    if (type == 0x0800 && len >= 14 + 20 + 8) { /* IPv4 / UDP broadcast       */
        uint32_t ihl = (uint32_t)(f[14] & 0x0F) * 4;
        if (f[14 + 9] != 17 || ihl < 20 || len < 14 + ihl + 8) return 0;
        uint16_t dport = (uint16_t)((f[14 + ihl + 2] << 8) | f[14 + ihl + 3]);
        if (dport == 68 || dport == WEBCFG_DISC_PORT || dport == WEBCFG_DISC_REPLY) return 1;
    }
    return 0;
}

static void ring_put(const uint8_t *f, uint32_t len, uint8_t side)
{
    uint32_t flags = wc_plat_irq_save();
    uint8_t idx = s_head;
    uint8_t next = (uint8_t)((idx + 1) % WC_RING_SLOTS);
    if (next == s_tail || s_ring[idx].ready) {
        wc_plat_irq_restore(flags);
        s_drops++;
        return;
    }
    s_head = next;
    wc_plat_irq_restore(flags);

    memcpy(s_ring[idx].data, f, len);
    s_ring[idx].len = (uint16_t)len;
    s_ring[idx].side = side;
    s_ring[idx].ready = 1;
    wc_plat_wakeup();
}

static int frame_in(const uint8_t *f, uint32_t len, uint8_t side)
{
    if (!s_ready || !f) return 0;
    int c = classify(f, len);
    if (c) ring_put(f, len, side);
    return c == 2;
}

int webcfg_frame_from_wire(const uint8_t *frame, uint32_t len)
{
    return frame_in(frame, len, SIDE_WIRE);
}

int webcfg_frame_from_air(const uint8_t *frame, uint32_t len)
{
    return frame_in(frame, len, SIDE_AIR);
}

/* ========================================================================== */
/* side learning (task context only)                                          */
/* ========================================================================== */
static void side_learn(const uint8_t *src, uint8_t side)
{
    int free_i = -1, old_i = 0;
    uint32_t now = wc_plat_now_ms();
    if (src[0] & 1) return;                       /* never learn multicast */
    for (int i = 0; i < WC_SIDES_MAX; i++) {
        if (s_sides[i].t && mac_eq(s_sides[i].mac, src)) {
            s_sides[i].side = side;
            s_sides[i].t = now ? now : 1;
            return;
        }
        if (!s_sides[i].t && free_i < 0) free_i = i;
        if (s_sides[i].t && (now - s_sides[i].t) > (now - s_sides[old_i].t)) old_i = i;
    }
    int i = free_i >= 0 ? free_i : old_i;
    memcpy(s_sides[i].mac, src, 6);
    s_sides[i].side = side;
    s_sides[i].t = now ? now : 1;
}

static int side_lookup(const uint8_t *dst)
{
    for (int i = 0; i < WC_SIDES_MAX; i++) {
        if (s_sides[i].t && mac_eq(s_sides[i].mac, dst)) {
            if (wc_plat_now_ms() - s_sides[i].t > 300000u) return -1;   /* 5 min */
            return s_sides[i].side;
        }
    }
    return -1;
}

/* ========================================================================== */
/* lwIP netif                                                                 */
/* ========================================================================== */
static err_t wc_linkoutput(struct netif *netif, struct pbuf *p)
{
    (void)netif;
    if (p->tot_len > sizeof(s_txbuf) || p->tot_len < 14) return ERR_BUF;
    uint16_t len = pbuf_copy_partial(p, s_txbuf, p->tot_len, 0);
    if (len < 60) {                                    /* pad runt frames */
        memset(s_txbuf + len, 0, 60 - len);
        len = 60;
    }
    int side = (s_txbuf[0] & 1) ? -1 : side_lookup(s_txbuf);
    if (side != SIDE_AIR)  wc_plat_wire_tx(s_txbuf, len);
    if (side != SIDE_WIRE) wc_plat_air_tx(s_txbuf, len);
    return ERR_OK;
}

static void update_ip_cache(void)
{
    s_ip_be = ip4_addr_get_u32(netif_ip4_addr(&s_nif));
}

static void wc_status_cb(struct netif *netif)
{
    char ip[16];
    uint8_t a[4];
    memcpy(a, netif_ip4_addr(netif), 4);
    update_ip_cache();
    if (s_ip_be == 0) {
        wc_plat_log("webcfg: waiting for DHCP (fallback %d.%d.%d.%d in %us)\r\n",
                    g_wc_store.fb_ip[0], g_wc_store.fb_ip[1], g_wc_store.fb_ip[2],
                    g_wc_store.fb_ip[3], WC_DHCP_FALLBACK_MS / 1000);
        return;
    }
    wc_ip_format(a, ip);
    wc_plat_log("webcfg: http://%s/ (%s)\r\n", ip,
                dhcp_supplied_address(netif) ? "DHCP" :
                (g_wc_store.ip_mode == WC_IP_STATIC ? "static" : "fallback"));
    if (dhcp_supplied_address(netif)) s_fallback = 0;
    s_announce_now = 1;
}

static err_t wc_netif_init(struct netif *netif)
{
    netif->name[0] = 'w';
    netif->name[1] = 'c';
    netif->output = etharp_output;
    netif->linkoutput = wc_linkoutput;
    netif->mtu = 1500;
    netif->hwaddr_len = 6;
    memcpy(netif->hwaddr, s_mac, 6);
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    return ERR_OK;
}

static void set_addr(const uint8_t ip[4], const uint8_t mask[4], const uint8_t gw[4])
{
    ip4_addr_t a, m, g;
    IP4_ADDR(&a, ip[0], ip[1], ip[2], ip[3]);
    IP4_ADDR(&m, mask[0], mask[1], mask[2], mask[3]);
    IP4_ADDR(&g, gw[0], gw[1], gw[2], gw[3]);
    netif_set_addr(&s_nif, &a, &m, &g);
    update_ip_cache();
}

static void net_apply(void)
{
    static const uint8_t zero[4] = {0, 0, 0, 0};
    dhcp_stop(&s_nif);
    s_fallback = 0;
    memcpy(s_hostname, g_wc_store.name, WC_NAME_LEN);
    s_hostname[WC_NAME_LEN] = 0;
    netif_set_hostname(&s_nif, s_hostname);
    if (g_wc_store.ip_mode == WC_IP_STATIC) {
        set_addr(g_wc_store.ip, g_wc_store.mask, g_wc_store.gw);
    } else {
        set_addr(zero, zero, zero);
        dhcp_start(&s_nif);
        s_dhcp_t0 = wc_plat_now_ms();
    }
}

static void check_fallback(void)
{
    if (g_wc_store.ip_mode != WC_IP_DHCP || s_fallback) return;
    if (dhcp_supplied_address(&s_nif)) return;
    if (wc_plat_now_ms() - s_dhcp_t0 < WC_DHCP_FALLBACK_MS) return;
    static const uint8_t zero[4] = {0, 0, 0, 0};
    s_fallback = 1;
    /* keep the DHCP client running: a later lease replaces the fallback */
    set_addr(g_wc_store.fb_ip, g_wc_store.fb_mask, zero);   /* -> status callback */
}

void wc_core_netinfo(struct wc_netinfo *ni)
{
    memcpy(ni->mac, s_mac, 6);
    memcpy(ni->base_mac, s_base_mac, 6);
    memcpy(ni->ip, netif_ip4_addr(&s_nif), 4);
    memcpy(ni->mask, netif_ip4_netmask(&s_nif), 4);
    memcpy(ni->gw, netif_ip4_gw(&s_nif), 4);
    ni->dhcp_bound = dhcp_supplied_address(&s_nif) ? 1 : 0;
    ni->fallback = s_fallback;
    ni->uptime_s = s_uptime_s;
}

/* ========================================================================== */
/* discovery                                                                  */
/*   - every node announces itself every 10 s (UDP broadcast, port 48556)     */
/*   - a request on port 48555 triggers an immediate announcement             */
/* ========================================================================== */
static void disc_send(struct udp_pcb *pcb, uint16_t port, const char *payload, uint16_t len)
{
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
    if (!p) return;
    pbuf_take(p, payload, len);
    udp_sendto_if(pcb, p, IP_ADDR_BROADCAST, port, &s_nif);
    pbuf_free(p);
}

static void disc_announce(void)
{
    char buf[256];
    wc_jw w;
    struct wc_status st;
    uint8_t ip[4];
    memset(&st, 0, sizeof(st));
    wc_plat_status(&st);
    memcpy(ip, netif_ip4_addr(&s_nif), 4);
    wc_jw_init(&w, buf, sizeof(buf));
    wc_jw_obj_begin(&w, NULL);
    wc_jw_str(&w, "t", "hlw");
    wc_jw_str(&w, "n", g_wc_store.name);
    wc_jw_mac(&w, "m", s_base_mac);
    wc_jw_ip(&w, "i", ip);
    wc_jw_uint(&w, "r", st.role);
    wc_jw_uint(&w, "s", st.sta_num);
    wc_jw_uint(&w, "f", st.freq);
    wc_jw_str(&w, "v", WEBCFG_VERSION);
    wc_jw_obj_end(&w);
    if (!w.overflow && s_reply_pcb) disc_send(s_reply_pcb, WEBCFG_DISC_REPLY, buf, (uint16_t)w.len);
    s_last_announce = wc_plat_now_ms();
}

static int parse_mac(const char *s, uint8_t mac[6])
{
    for (int i = 0; i < 6; i++) {
        char hx[3] = {s[3 * i], s[3 * i + 1], 0};
        if (wc_hex_decode(hx, &mac[i], 1) != 0) return -1;
        if (i < 5 && s[3 * i + 2] != ':') return -1;
    }
    return s[17] == 0 ? 0 : -1;
}

static void disc_rx_announce(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                             const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)pcb; (void)addr; (void)port;
    char buf[256];
    wc_jr *r = NULL;
    static wc_jr jr;                     /* task context only: static is fine */
    uint16_t n = pbuf_copy_partial(p, buf, sizeof(buf) - 1, 0);
    pbuf_free(p);
    buf[n] = 0;
    r = &jr;
    if (wc_jr_parse(r, buf, n) != 0) return;

    char t[8], ms[20], ips[16];
    struct wc_node nd;
    long v;
    memset(&nd, 0, sizeof(nd));
    if (wc_jr_str(r, "t", t, sizeof(t)) || strcmp(t, "hlw")) return;
    if (wc_jr_str(r, "m", ms, sizeof(ms)) || parse_mac(ms, nd.mac)) return;
    if (mac_eq(nd.mac, s_base_mac)) return;                 /* ourselves */
    if (wc_jr_str(r, "i", ips, sizeof(ips)) || wc_ip_parse(ips, nd.ip)) return;
    wc_jr_str(r, "n", nd.name, sizeof(nd.name));
    wc_jr_str(r, "v", nd.ver, sizeof(nd.ver));
    if (!wc_jr_long(r, "r", &v)) nd.role = (uint8_t)v;
    if (!wc_jr_long(r, "s", &v)) nd.sta = (uint8_t)v;
    if (!wc_jr_long(r, "f", &v)) nd.freq = (uint16_t)v;
    nd.seen_ms = wc_plat_now_ms();
    if (!nd.seen_ms) nd.seen_ms = 1;

    int slot = -1, oldest = 0;
    for (int i = 0; i < WC_MAX_NODES; i++) {
        if (s_nodes[i].seen_ms && mac_eq(s_nodes[i].mac, nd.mac)) { slot = i; break; }
        if (!s_nodes[i].seen_ms && slot < 0) slot = i;
        if (s_nodes[i].seen_ms < s_nodes[oldest].seen_ms) oldest = i;
    }
    if (slot < 0) slot = oldest;
    s_nodes[slot] = nd;
}

static void disc_rx_request(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                            const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)pcb; (void)addr; (void)port;
    char buf[8];
    uint16_t n = pbuf_copy_partial(p, buf, sizeof(buf), 0);
    pbuf_free(p);
    if (n >= 4 && memcmp(buf, "HLW?", 4) == 0) s_announce_now = 1;
}

void wc_core_disc_refresh(void)
{
    if (s_disc_pcb) disc_send(s_disc_pcb, WEBCFG_DISC_PORT, "HLW?", 4);
    s_announce_now = 1;
}

int wc_core_node_known(const uint8_t ip[4])
{
    uint32_t now = wc_plat_now_ms();
    for (int i = 0; i < WC_MAX_NODES; i++) {
        if (s_nodes[i].seen_ms && now - s_nodes[i].seen_ms <= WC_NODE_TTL_MS &&
            memcmp(s_nodes[i].ip, ip, 4) == 0) return 1;
    }
    return 0;
}

/* ========================================================================== */
/* link history & temperature                                                 */
/* ========================================================================== */
static int8_t clamp8(int v)
{
    return (int8_t)(v < -127 ? -127 : v > 127 ? 127 : v);
}

static void hist_sample(void)
{
    static struct wc_status st;
    uint32_t now = wc_plat_now_ms();
    uint32_t dt = now - s_hist_last;
    memset(&st, 0, sizeof(st));
    wc_plat_status(&st);

    struct wc_hist h;
    h.rssi = WC_NO_DATA;
    h.evm = WC_NO_DATA;
    h.temp = s_temp_ok ? clamp8(s_temp) : WC_NO_DATA;
    h.sta = st.sta_cnt;
    /* link quality: the AP we are attached to (station) or the best station */
    for (int i = 0; i < st.sta_cnt; i++) {
        if (h.rssi == WC_NO_DATA || st.sta[i].rssi > h.rssi) {
            h.rssi = clamp8(st.sta[i].rssi);
            h.evm = clamp8(st.sta[i].evm);
        }
    }
    uint32_t dtx = st.tot_tx - s_hist_tx, drx = st.tot_rx - s_hist_rx;
    s_hist_tx = st.tot_tx;
    s_hist_rx = st.tot_rx;
    if (s_hist_last == 0 || dt == 0) { dtx = 0; drx = 0; dt = 1000; }
    uint32_t tx = dtx * 1000u / dt, rx = drx * 1000u / dt;
    h.tx = (uint16_t)(tx > 65535u ? 65535u : tx);
    h.rx = (uint16_t)(rx > 65535u ? 65535u : rx);
    s_hist_last = now ? now : 1;

    s_hist[s_hist_head] = h;
    s_hist_head = (uint16_t)((s_hist_head + 1) % WC_HIST_N);
    if (s_hist_cnt < WC_HIST_N) s_hist_cnt++;
}

int wc_core_history(struct wc_hist *out, int max)
{
    int n = s_hist_cnt < max ? s_hist_cnt : max;
    int start = (s_hist_head + WC_HIST_N - n) % WC_HIST_N;
    for (int i = 0; i < n; i++) out[i] = s_hist[(start + i) % WC_HIST_N];
    return n;
}

int wc_core_temp(int *celsius)
{
    if (!s_temp_ok) return -1;
    *celsius = s_temp;
    return 0;
}

/* connection time of each associated station, sampled every second */
static struct { uint8_t mac[6]; uint8_t used; uint32_t since; } s_upt[WC_MAX_STA];
static uint32_t s_upt_last;

static void upt_poll(void)
{
    static struct wc_status st;
    uint32_t now = wc_plat_now_ms();
    if (s_upt_last && now - s_upt_last < 1000u) return;
    s_upt_last = now ? now : 1;
    memset(&st, 0, sizeof(st));
    if (wc_plat_status(&st) != 0) return;

    /* A station that booted before its radio link came up sits on its fallback
     * address; lwIP retries DHCP only every 60 s. Restart DHCP as soon as the
     * link is up so the node gets its real address within seconds. */
    static uint8_t link_was;
    uint8_t link = (st.state == 6);                  /* WNB_STATE_CONNECTED */
    if (link && !link_was && s_fallback && g_wc_store.ip_mode == WC_IP_DHCP) {
        wc_plat_log("webcfg: radio link up, retrying DHCP\r\n");
        dhcp_start(&s_nif);                          /* keeps the fallback until a lease */
    }
    link_was = link;

    for (int i = 0; i < WC_MAX_STA; i++) {           /* forget departed stations */
        if (!s_upt[i].used) continue;
        int found = 0;
        for (int j = 0; j < st.sta_cnt && j < WC_MAX_STA; j++)
            if (st.sta[j].connected && memcmp(st.sta[j].mac, s_upt[i].mac, 6) == 0) found = 1;
        if (!found) s_upt[i].used = 0;
    }
    for (int j = 0; j < st.sta_cnt && j < WC_MAX_STA; j++) {    /* new arrivals */
        if (!st.sta[j].connected) continue;
        int k = -1, f = -1;
        for (int i = 0; i < WC_MAX_STA; i++) {
            if (s_upt[i].used && memcmp(s_upt[i].mac, st.sta[j].mac, 6) == 0) k = i;
            else if (!s_upt[i].used && f < 0) f = i;
        }
        if (k < 0 && f >= 0) {
            memcpy(s_upt[f].mac, st.sta[j].mac, 6);
            s_upt[f].since = now;
            s_upt[f].used = 1;
        }
    }
}

int32_t wc_core_sta_uptime(const uint8_t mac[6])
{
    for (int i = 0; i < WC_MAX_STA; i++)
        if (s_upt[i].used && memcmp(s_upt[i].mac, mac, 6) == 0)
            return (int32_t)((wc_plat_now_ms() - s_upt[i].since) / 1000u);
    return -1;
}

static struct wc_mem s_mem;
static uint8_t  s_mem_ok;
static uint32_t s_mem_last, s_heap_min = 0xffffffffu, s_skb_min = 0xffffffffu;

static void mem_poll(void)
{
    uint32_t now = wc_plat_now_ms();
    if (s_mem_last && now - s_mem_last < 1000u) return;
    s_mem_last = now ? now : 1;
    struct wc_mem m;
    if (wc_plat_mem(&m) != 0) return;
    if (m.heap_free > m.heap_total) m.heap_free = m.heap_total;
    if (m.skb_free > m.skb_total) m.skb_free = m.skb_total;
    if (m.heap_free < s_heap_min) s_heap_min = m.heap_free;
    if (m.skb_free < s_skb_min) s_skb_min = m.skb_free;
    s_mem = m;
    s_mem_ok = 1;
}

int wc_core_mem(struct wc_mem *cur, uint32_t *heap_min_free, uint32_t *skb_min_free)
{
    if (!s_mem_ok) return -1;
    *cur = s_mem;
    *heap_min_free = s_heap_min;
    *skb_min_free = s_skb_min;
    return 0;
}

static void temp_poll(void)
{
    uint32_t now = wc_plat_now_ms();
    if (s_temp_last && now - s_temp_last < 30000u) return;
    s_temp_last = now ? now : 1;
    int t;
    if (wc_plat_temp(&t) == 0 && t > -60 && t < 160) {
        s_temp = t;
        s_temp_ok = 1;
    }
}

int wc_core_nodes(struct wc_node *out, int max)
{
    int n = 0;
    uint32_t now = wc_plat_now_ms();
    if (max <= 0) return 0;
    /* self first */
    struct wc_status st;
    memset(&st, 0, sizeof(st));
    wc_plat_status(&st);
    memset(&out[0], 0, sizeof(out[0]));
    memcpy(out[0].mac, s_base_mac, 6);
    memcpy(out[0].ip, netif_ip4_addr(&s_nif), 4);
    out[0].role = st.role;
    out[0].sta = st.sta_num;
    out[0].freq = st.freq;
    memcpy(out[0].name, g_wc_store.name, WC_NAME_LEN);
    out[0].name[WC_NAME_LEN - 1] = 0;
    strcpy(out[0].ver, WEBCFG_VERSION);
    out[0].self = 1;
    n = 1;
    for (int i = 0; i < WC_MAX_NODES && n < max; i++) {
        if (!s_nodes[i].seen_ms) continue;
        if (now - s_nodes[i].seen_ms > WC_NODE_TTL_MS) { s_nodes[i].seen_ms = 0; continue; }
        out[n] = s_nodes[i];
        out[n].seen_ms = now - s_nodes[i].seen_ms;   /* age */
        n++;
    }
    return n;
}

/* ========================================================================== */
/* deferred actions                                                           */
/* ========================================================================== */
void wc_core_schedule_reboot(uint32_t delay_ms)
{
    s_reboot_at = wc_plat_now_ms() + delay_ms;
    s_reboot_pending = 1;
}

void wc_core_schedule_factory(uint32_t delay_ms)
{
    s_factory_at = wc_plat_now_ms() + delay_ms;
    s_factory_pending = 1;
}

void wc_core_schedule_net_apply(uint32_t delay_ms)
{
    s_netapply_at = wc_plat_now_ms() + delay_ms;
    s_netapply_pending = 1;
}

static int due(uint32_t at)
{
    return (int32_t)(wc_plat_now_ms() - at) >= 0;
}

static void run_deferred(void)
{
    if (s_netapply_pending && due(s_netapply_at)) {
        s_netapply_pending = 0;
        net_apply();
    }
    if (s_factory_pending && due(s_factory_at)) {
        s_factory_pending = 0;
        wc_plat_log("webcfg: factory reset\r\n");
        g_wc_store.magic = 0;          /* never export the old web settings again */
        wc_plat_factory_reset();
    }
    if (s_reboot_pending && due(s_reboot_at)) {
        s_reboot_pending = 0;
        wc_plat_log("webcfg: reboot\r\n");
        wc_plat_reboot();
    }
}

/* ========================================================================== */
/* task                                                                       */
/* ========================================================================== */
static void process_ring(void)
{
    while (s_tail != s_head) {
        struct wc_slot *sl = &s_ring[s_tail];
        if (!sl->ready) break;                  /* producer still copying */
        side_learn(sl->data + 6, sl->side);
        struct pbuf *p = pbuf_alloc(PBUF_RAW, sl->len, PBUF_POOL);
        if (p) {
            pbuf_take(p, sl->data, sl->len);
            if (s_nif.input(p, &s_nif) != ERR_OK) pbuf_free(p);
        }
        sl->ready = 0;
        s_tail = (uint8_t)((s_tail + 1) % WC_RING_SLOTS);
    }
}

void wc_core_init(void)
{
    ip4_addr_t zero;
    ip4_addr_set_zero(&zero);
    lwip_init();
    netif_add(&s_nif, &zero, &zero, &zero, NULL, wc_netif_init, ethernet_input);
    netif_set_status_callback(&s_nif, wc_status_cb);
    netif_set_default(&s_nif);
    netif_set_up(&s_nif);
    netif_set_link_up(&s_nif);

    s_disc_pcb = udp_new();
    if (s_disc_pcb) {
        udp_bind(s_disc_pcb, IP_ADDR_ANY, WEBCFG_DISC_PORT);
        udp_recv(s_disc_pcb, disc_rx_request, NULL);
    }
    s_reply_pcb = udp_new();
    if (s_reply_pcb) {
        udp_bind(s_reply_pcb, IP_ADDR_ANY, WEBCFG_DISC_REPLY);
        udp_recv(s_reply_pcb, disc_rx_announce, NULL);
    }
    wc_http_init();
    net_apply();
    s_last_ms = wc_plat_now_ms();
    s_last_announce = s_last_ms - WC_ANNOUNCE_MS + 3000;   /* first one after 3 s */
    s_ready = 1;
    wc_plat_log("webcfg %s: web MAC %02x:%02x:%02x:%02x:%02x:%02x, fallback %d.%d.%d.%d\r\n",
                WEBCFG_VERSION, s_mac[0], s_mac[1], s_mac[2], s_mac[3], s_mac[4], s_mac[5],
                g_wc_store.fb_ip[0], g_wc_store.fb_ip[1], g_wc_store.fb_ip[2], g_wc_store.fb_ip[3]);
}

void wc_core_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t sleep = sys_timeouts_sleeptime();
        if (sleep > 100) sleep = 100;
        if (sleep == 0) sleep = 1;
        wc_plat_wait(sleep);

        process_ring();
        sys_check_timeouts();

        uint32_t now = wc_plat_now_ms();
        s_uptime_ms_acc += now - s_last_ms;
        s_last_ms = now;
        while (s_uptime_ms_acc >= 1000) { s_uptime_ms_acc -= 1000; s_uptime_s++; }

        if (g_wc_store.boot_try && s_uptime_s * 1000u >= WEBCFG_STABLE_MS) {
            g_wc_store.boot_try = 0;           /* we are stable: clear the guard */
            wc_core_store_commit();
        }
        check_fallback();
        if (s_announce_now || now - s_last_announce >= WC_ANNOUNCE_MS) {
            s_announce_now = 0;
            disc_announce();
        }
        temp_poll();
        mem_poll();
        upt_poll();
        if (s_hist_last == 0 || now - s_hist_last >= WC_HIST_MS) hist_sample();
        wc_http_poll();
        wc_client_poll();
        wc_diag_poll();
        run_deferred();
    }
}

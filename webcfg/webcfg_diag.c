/*
 * Network diagnostics from the management stack: ping, traceroute and a
 * minimal DNS resolver (A records only).
 *
 * One job at a time, everything runs in the webcfg task (NO_SYS lwIP):
 *  - ICMP goes through a raw PCB. Its receive callback only consumes the
 *    packets that belong to our job (echo replies with our identifier, and
 *    time-exceeded / unreachable errors quoting one of our echo requests);
 *    anything else goes on to lwIP's normal ICMP handling.
 *  - traceroute sends one ICMP echo per hop with TTL 1, 2, 3...
 *  - DNS: one UDP query to the configured server, else the one given by
 *    DHCP, else the gateway (most boxes relay DNS).
 */
#include <string.h>
#include "lwip/opt.h"
#include "lwip/raw.h"
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip.h"
#include "lwip/ip4.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/def.h"
#include "lwip/prot/ip4.h"
#include "lwip/prot/icmp.h"
#include "webcfg.h"
#include "webcfg_int.h"

#define DIAG_ID          0x4857u          /* "HW" */
#define DIAG_TIMEOUT_MS  1500u
#define DNS_TIMEOUT_MS   2500u
#define DNS_PORT         53

static struct raw_pcb *s_raw;
static struct udp_pcb *s_dns;
static uint8_t  s_dhcp_dns[4];

static struct wc_diag s_d;               /* public state (webcfg_int.h) */
static uint16_t s_seq;                   /* sequence of the probe in flight */
static uint32_t s_sent_at, s_next_at;
static uint8_t  s_wait;                  /* a probe is in flight           */
static uint8_t  s_dns_try;
static uint16_t s_dns_id;
static uint8_t  s_dns_srv[4];

/* ---- DNS server given by DHCP (called from lwIP's dhcp.c) ---------------- */
void dns_setserver(u8_t numdns, const ip_addr_t *dnsserver)
{
    if (numdns != 0 || !dnsserver) return;
    uint32_t v = ip4_addr_get_u32(ip_2_ip4(dnsserver));
    memcpy(s_dhcp_dns, &v, 4);
}

void wc_diag_dns_server(uint8_t out[4])
{
    static const uint8_t zero[4];
    if (memcmp(g_wc_store.dns, zero, 4) != 0) { memcpy(out, g_wc_store.dns, 4); return; }
    if (g_wc_store.ip_mode != WC_IP_STATIC && memcmp(s_dhcp_dns, zero, 4) != 0) {
        memcpy(out, s_dhcp_dns, 4);
        return;
    }
    struct wc_netinfo ni;
    wc_core_netinfo(&ni);
    memcpy(out, ni.gw, 4);
}

const struct wc_diag *wc_diag_state(void) { return &s_d; }

static void finish(uint8_t state, const char *err)
{
    s_d.state = state;
    s_wait = 0;
    if (err) { strncpy(s_d.err, err, sizeof(s_d.err) - 1); s_d.err[sizeof(s_d.err) - 1] = 0; }
}

static struct wc_diag_res *add_res(uint16_t n)
{
    if (s_d.nres >= WC_DIAG_MAX_RES) {               /* keep the latest lines */
        memmove(&s_d.res[0], &s_d.res[1], sizeof(s_d.res[0]) * (WC_DIAG_MAX_RES - 1));
        s_d.nres = WC_DIAG_MAX_RES - 1;
    }
    struct wc_diag_res *r = &s_d.res[s_d.nres++];
    memset(r, 0, sizeof(*r));
    r->n = n;
    r->ms = -1;
    return r;
}

/* ---- ICMP ------------------------------------------------------------------ */
static void send_probe(void)
{
    uint16_t len = (uint16_t)(sizeof(struct icmp_echo_hdr) + s_d.size);
    struct pbuf *p = pbuf_alloc(PBUF_IP, len, PBUF_RAM);
    if (!p) { finish(WC_DIAG_ERROR, "no memory"); return; }
    struct icmp_echo_hdr *h = (struct icmp_echo_hdr *)p->payload;
    ICMPH_TYPE_SET(h, ICMP_ECHO);
    ICMPH_CODE_SET(h, 0);
    h->id = lwip_htons(DIAG_ID);
    h->seqno = lwip_htons(++s_seq);
    uint8_t *d = (uint8_t *)p->payload + sizeof(*h);
    for (uint16_t i = 0; i < s_d.size; i++) d[i] = (uint8_t)('a' + i % 23);
    h->chksum = 0;
    h->chksum = inet_chksum(h, len);

    ip_addr_t dst;
    IP4_ADDR(ip_2_ip4(&dst), s_d.ip[0], s_d.ip[1], s_d.ip[2], s_d.ip[3]);
    s_raw->ttl = s_d.type == WC_DIAG_TRACE ? (u8_t)(s_d.done + 1) : 64;
    s_sent_at = wc_plat_now_ms();
    s_wait = 1;
    s_d.sent++;
    err_t e = raw_sendto(s_raw, p, &dst);
    pbuf_free(p);
    if (e != ERR_OK && e != ERR_RTE) {
        /* ARP pending etc. is not an error: the probe just times out */
    }
}

static void probe_result(const uint8_t from[4], int reached, uint8_t ttl)
{
    uint32_t ms = wc_plat_now_ms() - s_sent_at;
    if (ms > 30000u) ms = 30000u;
    struct wc_diag_res *r = add_res((uint16_t)(s_d.done + 1));
    memcpy(r->ip, from, 4);
    r->ms = (int16_t)ms;
    r->ttl = ttl;
    r->reached = (uint8_t)reached;
    s_d.recv++;
    if (s_d.recv == 1 || ms < s_d.min) s_d.min = (uint16_t)ms;
    if (ms > s_d.max) s_d.max = (uint16_t)ms;
    s_d.sum += ms;
    s_wait = 0;
    s_d.done++;
    if (s_d.type == WC_DIAG_TRACE && (reached || s_d.done >= s_d.count)) finish(WC_DIAG_DONE, NULL);
    else if (s_d.type == WC_DIAG_PING && s_d.done >= s_d.count) finish(WC_DIAG_DONE, NULL);
}

static u8_t raw_rx(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *addr)
{
    (void)arg; (void)pcb;
    if (!s_wait || p->tot_len < 20 + 8) return 0;
    uint8_t b[20 + 8 + 20 + 8];
    uint16_t n = pbuf_copy_partial(p, b, sizeof(b), 0);
    uint16_t ihl = (uint16_t)((b[0] & 0x0F) * 4);
    if (ihl < 20 || n < ihl + 8) return 0;
    const uint8_t *ic = b + ihl;
    uint8_t from[4];
    uint32_t a = ip4_addr_get_u32(ip_2_ip4(addr));
    memcpy(from, &a, 4);

    if (ic[0] == ICMP_ER) {                                    /* echo reply */
        if (((ic[4] << 8) | ic[5]) != DIAG_ID || ((ic[6] << 8) | ic[7]) != s_seq) return 0;
        probe_result(from, 1, b[8]);
        pbuf_free(p);
        return 1;
    }
    if (ic[0] == ICMP_TE || ic[0] == ICMP_DUR) {   /* time exceeded / unreachable */
        const uint8_t *oip = ic + 8;                           /* quoted IP header */
        if (n < ihl + 8 + 20 + 8) return 0;
        uint16_t oihl = (uint16_t)((oip[0] & 0x0F) * 4);
        if (oihl != 20 || oip[9] != IP_PROTO_ICMP) return 0;
        const uint8_t *oic = oip + 20;
        if (oic[0] != ICMP_ECHO || ((oic[4] << 8) | oic[5]) != DIAG_ID || ((oic[6] << 8) | oic[7]) != s_seq)
            return 0;
        if (ic[0] == ICMP_DUR) {
            struct wc_diag_res *r = add_res((uint16_t)(s_d.done + 1));
            memcpy(r->ip, from, 4);
            r->ms = (int16_t)(wc_plat_now_ms() - s_sent_at);
            r->unreach = (uint8_t)(ic[1] + 1);           /* ICMP code + 1 */
            pbuf_free(p);
            s_wait = 0;
            s_d.done++;
            if (s_d.type == WC_DIAG_TRACE || s_d.done >= s_d.count) finish(WC_DIAG_DONE, NULL);
            return 1;
        }
        if (s_d.type == WC_DIAG_TRACE) probe_result(from, 0, b[8]);
        else return 0;
        pbuf_free(p);
        return 1;
    }
    return 0;
}

/* ---- DNS ------------------------------------------------------------------- */
static void dns_query(void)
{
    char *name = s_d.host;
    uint16_t nl = (uint16_t)strlen(name);
    uint16_t len = (uint16_t)(12 + nl + 2 + 4);
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM);
    if (!p) { finish(WC_DIAG_ERROR, "no memory"); return; }
    uint8_t *q = (uint8_t *)p->payload;
    memset(q, 0, 12);
    s_dns_id = (uint16_t)LWIP_RAND();
    q[0] = (uint8_t)(s_dns_id >> 8); q[1] = (uint8_t)s_dns_id;
    q[2] = 0x01;                                  /* recursion desired */
    q[5] = 1;                                     /* one question      */
    uint8_t *o = q + 12;
    const char *s = name;
    while (*s) {
        const char *dot = strchr(s, '.');
        uint16_t l = (uint16_t)(dot ? (uint16_t)(dot - s) : strlen(s));
        *o++ = (uint8_t)l;
        memcpy(o, s, l); o += l;
        s += l;
        if (*s == '.') s++;
    }
    *o++ = 0;
    *o++ = 0; *o++ = 1;                           /* type A   */
    *o++ = 0; *o++ = 1;                           /* class IN */
    ip_addr_t dst;
    IP4_ADDR(ip_2_ip4(&dst), s_dns_srv[0], s_dns_srv[1], s_dns_srv[2], s_dns_srv[3]);
    udp_sendto(s_dns, p, &dst, DNS_PORT);
    pbuf_free(p);
    s_sent_at = wc_plat_now_ms();
    s_dns_try++;
}

static int skip_name(const uint8_t *m, int len, int o)
{
    while (o < len) {
        uint8_t l = m[o];
        if (l == 0) return o + 1;
        if ((l & 0xC0) == 0xC0) return o + 2;
        if (l > 63) return -1;
        o += 1 + l;
    }
    return -1;
}

static void dns_rx(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)pcb; (void)addr;
    static uint8_t m[512];
    if (s_d.state != WC_DIAG_RESOLVE || port != DNS_PORT) { pbuf_free(p); return; }
    int len = pbuf_copy_partial(p, m, sizeof(m), 0);
    pbuf_free(p);
    if (len < 12 || ((m[0] << 8) | m[1]) != s_dns_id || !(m[2] & 0x80)) return;
    if ((m[3] & 0x0F) == 3) { finish(WC_DIAG_ERROR, "unknown host"); return; }
    if ((m[3] & 0x0F) != 0) { finish(WC_DIAG_ERROR, "DNS error"); return; }
    int qd = (m[4] << 8) | m[5], an = (m[6] << 8) | m[7];
    int o = 12;
    for (int i = 0; i < qd && o > 0; i++) { o = skip_name(m, len, o); if (o > 0) o += 4; }
    for (int i = 0; i < an && o > 0 && o < len; i++) {
        o = skip_name(m, len, o);
        if (o < 0 || o + 10 > len) break;
        int type = (m[o] << 8) | m[o + 1], cls = (m[o + 2] << 8) | m[o + 3];
        int rdl = (m[o + 8] << 8) | m[o + 9];
        o += 10;
        if (o + rdl > len) break;
        if (type == 1 && cls == 1 && rdl == 4) {
            memcpy(s_d.ip, m + o, 4);
            s_d.state = WC_DIAG_RUN;
            s_next_at = wc_plat_now_ms();
            return;
        }
        o += rdl;
    }
    finish(WC_DIAG_ERROR, "unknown host");
}

/* ---- job control ----------------------------------------------------------- */
int wc_diag_init(void)
{
    if (!s_raw) {
        s_raw = raw_new(IP_PROTO_ICMP);
        if (!s_raw) return -1;
        raw_recv(s_raw, raw_rx, NULL);
        raw_bind(s_raw, IP_ADDR_ANY);
    }
    if (!s_dns) {
        s_dns = udp_new();
        if (!s_dns) return -1;
        udp_bind(s_dns, IP_ADDR_ANY, 0);
        udp_recv(s_dns, dns_rx, NULL);
    }
    return 0;
}

int wc_diag_start(uint8_t type, const char *host, uint16_t count, uint16_t size, uint16_t interval_ms)
{
    if (s_d.state == WC_DIAG_RESOLVE || s_d.state == WC_DIAG_RUN) return -1;
    if (wc_diag_init() != 0) return -2;
    memset(&s_d, 0, sizeof(s_d));
    s_d.type = type;
    s_d.count = count;
    s_d.size = size;
    s_d.interval = interval_ms;
    strncpy(s_d.host, host, sizeof(s_d.host) - 1);
    s_wait = 0;
    s_seq = (uint16_t)LWIP_RAND();
    if (wc_ip_parse(host, s_d.ip) == 0) {
        s_d.state = WC_DIAG_RUN;
        s_next_at = wc_plat_now_ms();
    } else {
        wc_diag_dns_server(s_dns_srv);
        if (s_dns_srv[0] == 0) { finish(WC_DIAG_ERROR, "no DNS server"); return 0; }
        s_d.state = WC_DIAG_RESOLVE;
        s_dns_try = 0;
        dns_query();
    }
    return 0;
}

void wc_diag_stop(void)
{
    if (s_d.state == WC_DIAG_RESOLVE || s_d.state == WC_DIAG_RUN) finish(WC_DIAG_DONE, "stopped");
}

void wc_diag_poll(void)
{
    uint32_t now = wc_plat_now_ms();
    if (s_d.state == WC_DIAG_RESOLVE) {
        if (now - s_sent_at >= DNS_TIMEOUT_MS) {
            if (s_dns_try < 2) dns_query();
            else finish(WC_DIAG_ERROR, "DNS timeout");
        }
        return;
    }
    if (s_d.state != WC_DIAG_RUN) return;
    if (s_wait) {
        if (now - s_sent_at < DIAG_TIMEOUT_MS) return;
        s_wait = 0;                                   /* timeout: line with ms = -1 */
        add_res((uint16_t)(s_d.done + 1));
        s_d.done++;
        if (s_d.done >= s_d.count) { finish(WC_DIAG_DONE, NULL); return; }
        if (s_d.type == WC_DIAG_TRACE) s_next_at = now;
    }
    if (s_d.type == WC_DIAG_TRACE) {
        if (!s_wait) send_probe();
        return;
    }
    if ((int32_t)(now - s_next_at) >= 0) {
        s_next_at = now + s_d.interval;
        send_probe();
    }
}

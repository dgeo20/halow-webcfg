/*
 * webcfg_client.c - pushes a radio configuration to other nodes (group
 * configuration). The node the user is logged on acts as an HTTP client and
 * sends POST /api/radio to each selected peer in turn, reusing the user's
 * Authorization header (same admin password expected on every node).
 *
 * Only peers found by discovery are accepted as targets (checked by the API).
 */
#include <string.h>
#include "lwip/tcp.h"
#include "webcfg_int.h"

#define WC_CLIENT_TIMEOUT_MS  8000u
#define WC_CLIENT_BODY_MAX    1024
#define WC_CLIENT_AUTH_MAX    160

static struct wc_group_res s_res[WC_GROUP_MAX];
static int       s_n, s_cur = -1;
static char      s_auth[WC_CLIENT_AUTH_MAX];
static char      s_body[WC_CLIENT_BODY_MAX];
static uint32_t  s_blen;
static struct tcp_pcb *s_pcb;
static uint32_t  s_t0;
static char      s_rx[16];
static uint8_t   s_rxlen;

static void next_target(void);

static void finish(int code)
{
    if (s_pcb) {
        struct tcp_pcb *p = s_pcb;
        s_pcb = NULL;
        tcp_arg(p, NULL);
        tcp_recv(p, NULL);
        tcp_err(p, NULL);
        tcp_sent(p, NULL);
        if (tcp_close(p) != ERR_OK) tcp_abort(p);
    }
    if (s_cur >= 0 && s_cur < s_n) s_res[s_cur].code = (int16_t)code;
    s_cur++;
    /* next one is started from the poll loop (never from inside a callback) */
}

static int parse_code(void)
{
    /* "HTTP/1.1 200" */
    if (s_rxlen < 12 || memcmp(s_rx, "HTTP/1.", 7) != 0) return -3;
    int c = 0;
    for (int i = 9; i < 12; i++) {
        if (s_rx[i] < '0' || s_rx[i] > '9') return -3;
        c = c * 10 + (s_rx[i] - '0');
    }
    return c;
}

static err_t cl_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg; (void)err;
    if (!p) {                                        /* closed by peer */
        finish(s_rxlen >= 12 ? parse_code() : -3);
        return ERR_OK;
    }
    uint16_t room = (uint16_t)(sizeof(s_rx) - s_rxlen);
    uint16_t n = p->tot_len < room ? p->tot_len : room;
    pbuf_copy_partial(p, s_rx + s_rxlen, n, 0);
    s_rxlen = (uint8_t)(s_rxlen + n);
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    if (s_rxlen >= 12) finish(parse_code());
    return ERR_OK;
}

static void cl_err(void *arg, err_t err)
{
    (void)arg; (void)err;
    s_pcb = NULL;                                    /* already freed */
    finish(-2);
}

static size_t cat(char *d, size_t at, size_t cap, const char *s)
{
    while (*s && at + 1 < cap) d[at++] = *s++;
    d[at] = 0;
    return at;
}

static err_t cl_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK) { finish(-2); return ERR_OK; }
    char hdr[320], num[12];
    size_t h = 0;
    uint32_t v = s_blen;
    int k = 0;
    char tmp[12];
    do { tmp[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (int i = 0; i < k; i++) num[i] = tmp[k - 1 - i];
    num[k] = 0;
    char ipstr[16];
    wc_ip_format(s_res[s_cur].ip, ipstr);
    h = cat(hdr, h, sizeof(hdr), "POST /api/radio HTTP/1.1\r\nHost: ");
    h = cat(hdr, h, sizeof(hdr), ipstr);
    h = cat(hdr, h, sizeof(hdr), "\r\nAuthorization: ");
    h = cat(hdr, h, sizeof(hdr), s_auth);
    h = cat(hdr, h, sizeof(hdr), "\r\nX-Webcfg: 1\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: ");
    h = cat(hdr, h, sizeof(hdr), num);
    h = cat(hdr, h, sizeof(hdr), "\r\n\r\n");
    if (tcp_write(pcb, hdr, (u16_t)h, TCP_WRITE_FLAG_COPY | TCP_WRITE_FLAG_MORE) != ERR_OK ||
        tcp_write(pcb, s_body, (u16_t)s_blen, TCP_WRITE_FLAG_COPY) != ERR_OK) {
        finish(-4);
        return ERR_OK;
    }
    tcp_output(pcb);
    return ERR_OK;
}

static void next_target(void)
{
    while (s_cur >= 0 && s_cur < s_n) {
        ip_addr_t ip;
        IP_ADDR4(&ip, s_res[s_cur].ip[0], s_res[s_cur].ip[1], s_res[s_cur].ip[2], s_res[s_cur].ip[3]);
        s_res[s_cur].code = 1;                       /* running */
        s_rxlen = 0;
        s_t0 = wc_plat_now_ms();
        s_pcb = tcp_new();
        if (!s_pcb) { s_res[s_cur].code = -5; s_cur++; continue; }
        tcp_arg(s_pcb, NULL);
        tcp_err(s_pcb, cl_err);
        tcp_recv(s_pcb, cl_recv);
        if (tcp_connect(s_pcb, &ip, WEBCFG_HTTP_PORT, cl_connected) != ERR_OK) {
            struct tcp_pcb *p = s_pcb;
            s_pcb = NULL;
            tcp_abort(p);
            s_res[s_cur].code = -2;
            s_cur++;
            continue;
        }
        return;
    }
}

int wc_client_start(const uint8_t (*ips)[4], int n, const char *auth,
                    const char *body, uint32_t blen)
{
    if (s_cur >= 0 && s_cur < s_n) return -1;        /* busy */
    if (n <= 0 || n > WC_GROUP_MAX || blen >= WC_CLIENT_BODY_MAX) return -2;
    size_t al = strlen(auth);
    if (al == 0 || al >= sizeof(s_auth)) return -3;
    memcpy(s_auth, auth, al + 1);
    memcpy(s_body, body, blen);
    s_blen = blen;
    s_n = n;
    for (int i = 0; i < n; i++) {
        memcpy(s_res[i].ip, ips[i], 4);
        s_res[i].code = 0;
    }
    s_cur = 0;
    next_target();
    return 0;
}

int wc_client_status(struct wc_group_res *out, int max, int *busy)
{
    int n = s_n < max ? s_n : max;
    memcpy(out, s_res, (size_t)n * sizeof(*out));
    *busy = (s_cur >= 0 && s_cur < s_n);
    return n;
}

void wc_client_poll(void)
{
    if (s_cur < 0 || s_cur >= s_n) {
        if (s_cur >= s_n && s_n) memset(s_auth, 0, sizeof(s_auth));   /* done */
        return;
    }
    if (s_pcb && wc_plat_now_ms() - s_t0 > WC_CLIENT_TIMEOUT_MS) {
        struct tcp_pcb *p = s_pcb;
        s_pcb = NULL;
        tcp_arg(p, NULL); tcp_recv(p, NULL); tcp_err(p, NULL);
        tcp_abort(p);
        s_res[s_cur].code = -1;                      /* timeout */
        s_cur++;
    }
    if (!s_pcb) next_target();
}

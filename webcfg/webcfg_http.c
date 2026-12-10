/*
 * webcfg_http.c - minimal HTTP/1.1 server on the lwIP raw TCP API.
 *
 *  - one request per connection (Connection: close), up to WC_HTTP_CONNS
 *  - HTTP Basic authentication on every resource
 *  - POST requests must carry "X-Webcfg: 1" (blocks cross-site forms, CSRF)
 *  - static UI served gzip-compressed straight from flash (no copy)
 */
#include <string.h>
#include "lwip/tcp.h"
#include "webcfg_int.h"

#define WC_HTTP_CONNS     3
#define WC_REQ_MAX        1792
#define WC_RESP_MAX       2560
#define WC_HDR_MAX        384
#define WC_CONN_TIMEOUT   15000u

enum { HC_FREE = 0, HC_RECV, HC_SEND, HC_CLOSING };

struct hconn {
    uint8_t          state;
    struct tcp_pcb  *pcb;
    uint32_t         t_last;
    uint16_t         rlen;
    char             req[WC_REQ_MAX + 1];
    char             hdr[WC_HDR_MAX];
    uint16_t         hdr_len, hdr_off;
    const uint8_t   *body;
    uint32_t         body_len, body_off;
    uint8_t          body_copy;           /* body lives in resp[] -> copy     */
    char             resp[WC_RESP_MAX];
};

static struct hconn     s_conns[WC_HTTP_CONNS];
static struct tcp_pcb  *s_listen;
static uint32_t         s_auth_fail_t;
static uint8_t          s_auth_fails;

/* ---------------------------------------------------------------------------- */
static size_t cpy(char *dst, size_t at, size_t cap, const char *s)
{
    while (*s && at + 1 < cap) dst[at++] = *s++;
    dst[at] = 0;
    return at;
}

static size_t cpy_u(char *dst, size_t at, size_t cap, unsigned long v)
{
    char tmp[16];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 15);
    while (n && at + 1 < cap) dst[at++] = tmp[--n];
    dst[at] = 0;
    return at;
}

static int ci_prefix(const char *s, const char *prefix)
{
    while (*prefix) {
        char a = *s++, b = *prefix++;
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 204: return "No Content";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    default:  return "Error";
    }
}

/* ---------------------------------------------------------------------------- */
static void hc_free(struct hconn *c)
{
    if (c->pcb) {
        tcp_arg(c->pcb, NULL);
        tcp_recv(c->pcb, NULL);
        tcp_sent(c->pcb, NULL);
        tcp_err(c->pcb, NULL);
        tcp_poll(c->pcb, NULL, 0);
    }
    c->pcb = NULL;
    c->state = HC_FREE;
}

/* Graceful close. tcp_close() only fails on ERR_MEM: the connection then
 * stays in HC_CLOSING and the poll callback retries (and aborts if needed),
 * because tcp_abort() must not be called from inside other callbacks. */
static void hc_close(struct hconn *c)
{
    if (c->pcb) {
        struct tcp_pcb *pcb = c->pcb;
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        if (tcp_close(pcb) == ERR_OK) {
            tcp_arg(pcb, NULL);
            tcp_err(pcb, NULL);
            tcp_poll(pcb, NULL, 0);
            c->pcb = NULL;
            c->state = HC_FREE;
        } else {
            c->state = HC_CLOSING;
        }
    } else {
        hc_free(c);
    }
}

static void hc_abort(struct hconn *c)
{
    struct tcp_pcb *pcb = c->pcb;
    hc_free(c);
    if (pcb) tcp_abort(pcb);
}

/* queue as much of the response as the send buffer accepts */
static void hc_push(struct hconn *c)
{
    struct tcp_pcb *pcb = c->pcb;
    if (!pcb) return;
    while (c->hdr_off < c->hdr_len) {
        u16_t room = tcp_sndbuf(pcb);
        u16_t n = (u16_t)(c->hdr_len - c->hdr_off);
        if (n > room) n = room;
        if (!n) break;
        if (tcp_write(pcb, c->hdr + c->hdr_off, n, TCP_WRITE_FLAG_COPY |
                      (c->body_len ? TCP_WRITE_FLAG_MORE : 0)) != ERR_OK) break;
        c->hdr_off = (uint16_t)(c->hdr_off + n);
    }
    while (c->hdr_off == c->hdr_len && c->body_off < c->body_len) {
        u16_t room = tcp_sndbuf(pcb);
        uint32_t n = c->body_len - c->body_off;
        if (n > room) n = room;
        if (n > 0xFFFF) n = 0xFFFF;
        if (!n) break;
        u8_t fl = c->body_copy ? TCP_WRITE_FLAG_COPY : 0;
        if (c->body_off + n < c->body_len) fl |= TCP_WRITE_FLAG_MORE;
        if (tcp_write(pcb, c->body + c->body_off, (u16_t)n, fl) != ERR_OK) break;
        c->body_off += n;
    }
    tcp_output(pcb);
    if (c->hdr_off == c->hdr_len && c->body_off == c->body_len) {
        hc_close(c);      /* graceful: queued data is still delivered */
    }
}

static void hc_respond(struct hconn *c, int code, const char *ctype,
                       const uint8_t *body, uint32_t blen, int copy,
                       const char *extra)
{
    size_t h = 0;
    h = cpy(c->hdr, h, WC_HDR_MAX, "HTTP/1.1 ");
    h = cpy_u(c->hdr, h, WC_HDR_MAX, (unsigned long)code);
    h = cpy(c->hdr, h, WC_HDR_MAX, " ");
    h = cpy(c->hdr, h, WC_HDR_MAX, status_text(code));
    h = cpy(c->hdr, h, WC_HDR_MAX, "\r\nConnection: close\r\nContent-Length: ");
    h = cpy_u(c->hdr, h, WC_HDR_MAX, blen);
    if (ctype) {
        h = cpy(c->hdr, h, WC_HDR_MAX, "\r\nContent-Type: ");
        h = cpy(c->hdr, h, WC_HDR_MAX, ctype);
    }
    h = cpy(c->hdr, h, WC_HDR_MAX,
            "\r\nCache-Control: no-store\r\nX-Frame-Options: DENY"
            "\r\nX-Content-Type-Options: nosniff\r\n");
    if (extra) h = cpy(c->hdr, h, WC_HDR_MAX, extra);
    h = cpy(c->hdr, h, WC_HDR_MAX, "\r\n");
    c->hdr_len = (uint16_t)h;
    c->hdr_off = 0;
    c->body = body;
    c->body_len = blen;
    c->body_off = 0;
    c->body_copy = (uint8_t)copy;
    c->state = HC_SEND;
    hc_push(c);
}

static void hc_json(struct hconn *c, int code, const char *json, uint32_t len)
{
    hc_respond(c, code, "application/json", (const uint8_t *)json, len, 1, NULL);
}

static void hc_error(struct hconn *c, int code, const char *msg)
{
    wc_jw w;
    wc_jw_init(&w, c->resp, sizeof(c->resp));
    wc_jw_obj_begin(&w, NULL);
    wc_jw_bool(&w, "ok", 0);
    wc_jw_str(&w, "err", msg);
    wc_jw_obj_end(&w);
    hc_json(c, code, c->resp, (uint32_t)w.len);
}

/* ---------------------------------------------------------------------------- */
static int check_auth(const char *value)
{
    char dec[96];
    while (*value == ' ') value++;
    if (!ci_prefix(value, "basic ")) return 0;
    value += 6;
    while (*value == ' ') value++;
    size_t n = 0;
    while (value[n] && value[n] != '\r' && value[n] != ' ') n++;
    int d = wc_base64_decode(value, n, (uint8_t *)dec, sizeof(dec) - 1);
    if (d <= 0) return 0;
    dec[d] = 0;
    char *colon = strchr(dec, ':');
    if (!colon) return 0;
    *colon = 0;
    int ok = wc_auth_check(dec, colon + 1);
    memset(dec, 0, sizeof(dec));
    return ok;
}

static void hc_dispatch(struct hconn *c, char *method, char *path,
                        const char *auth, int has_xhdr, char *body, uint32_t blen)
{
    uint32_t now = wc_plat_now_ms();

    /* brute-force brake: after 8 failures, refuse for 30 s */
    if (s_auth_fails >= 8 && now - s_auth_fail_t < 30000u) {
        hc_error(c, 429, "too many failed logins, wait 30 s");
        return;
    }
    if (!auth || !check_auth(auth)) {
        if (auth) {
            if (now - s_auth_fail_t > 30000u) s_auth_fails = 0;
            s_auth_fails++;
            s_auth_fail_t = now;
        }
        hc_respond(c, 401, "text/plain", (const uint8_t *)"auth required", 13, 0,
                   "WWW-Authenticate: Basic realm=\"HaLow bridge\", charset=\"UTF-8\"\r\n");
        return;
    }
    s_auth_fails = 0;

    /* strip query string */
    char *q = strchr(path, '?');
    if (q) *q = 0;

    if (strcmp(method, "GET") == 0 && (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)) {
        hc_respond(c, 200, "text/html; charset=utf-8", wc_www_index_gz, wc_www_index_gz_len, 0,
                   "Content-Encoding: gzip\r\n"
                   "Content-Security-Policy: default-src 'self' 'unsafe-inline'; img-src 'self' data:\r\n");
        return;
    }
    if (strncmp(path, "/api/", 5) == 0) {
        if (strcmp(method, "POST") == 0 && !has_xhdr) {
            hc_error(c, 403, "missing X-Webcfg header");
            return;
        }
        if (strcmp(method, "GET") && strcmp(method, "POST")) {
            hc_error(c, 405, "method not allowed");
            return;
        }
        wc_jw w;
        wc_jw_init(&w, c->resp, sizeof(c->resp));
        int code = wc_api_handle(method, path + 5, body, blen, &w, auth);
        if (w.overflow) {
            hc_error(c, 500, "response too large");
            return;
        }
        hc_json(c, code, c->resp, (uint32_t)w.len);
        return;
    }
    if (strcmp(path, "/favicon.ico") == 0) {
        hc_respond(c, 204, NULL, NULL, 0, 0, NULL);
        return;
    }
    hc_error(c, 404, "not found");
}

/* returns 1 when a full request was handled */
static int hc_parse(struct hconn *c)
{
    char *end = strstr(c->req, "\r\n\r\n");
    if (!end) {
        if (c->rlen >= WC_REQ_MAX) { hc_error(c, 413, "request too large"); return 1; }
        return 0;
    }
    uint32_t hdr_len = (uint32_t)(end - c->req) + 4;

    /* request line */
    char *method = c->req;
    char *sp1 = strchr(method, ' ');
    if (!sp1 || sp1 > end) { hc_error(c, 400, "bad request line"); return 1; }
    *sp1 = 0;
    char *path = sp1 + 1;
    char *sp2 = strchr(path, ' ');
    if (!sp2 || sp2 > end) { hc_error(c, 400, "bad request line"); return 1; }
    *sp2 = 0;
    char *line = strstr(sp2 + 1, "\r\n");
    if (!line) { hc_error(c, 400, "bad request"); return 1; }

    /* headers */
    const char *auth = NULL;
    int has_xhdr = 0;
    long clen = 0;
    while (line && line < end) {
        line += 2;
        char *eol = strstr(line, "\r\n");
        if (!eol || line == eol) break;
        if (ci_prefix(line, "authorization:")) {
            auth = line + 14;
        } else if (ci_prefix(line, "content-length:")) {
            const char *v = line + 15;
            while (*v == ' ') v++;
            clen = 0;
            while (*v >= '0' && *v <= '9' && clen < 100000) clen = clen * 10 + (*v++ - '0');
        } else if (ci_prefix(line, "x-webcfg:")) {
            has_xhdr = 1;
        }
        *eol = 0;                     /* terminate header value */
        line = eol;
    }
    if (clen < 0 || hdr_len + (uint32_t)clen > WC_REQ_MAX) {
        hc_error(c, 413, "request too large");
        return 1;
    }
    if (c->rlen < hdr_len + (uint32_t)clen) {   /* caller checked already */
        hc_error(c, 400, "truncated body");
        return 1;
    }
    char *body = c->req + hdr_len;
    body[clen] = 0;
    hc_dispatch(c, method, path, auth, has_xhdr, body, (uint32_t)clen);
    return 1;
}

/* ---------------------------------------------------------------------------- */
static err_t hc_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    struct hconn *c = (struct hconn *)arg;
    (void)err;
    if (!c) {
        if (p) { tcp_recved(pcb, p->tot_len); pbuf_free(p); }
        return ERR_OK;
    }
    if (!p) {                                   /* peer closed */
        hc_close(c);
        return ERR_OK;
    }
    tcp_recved(pcb, p->tot_len);
    if (c->state != HC_RECV) {                  /* ignore pipelined data */
        pbuf_free(p);
        return ERR_OK;
    }
    uint16_t room = (uint16_t)(WC_REQ_MAX - c->rlen);
    uint16_t n = p->tot_len < room ? p->tot_len : room;
    pbuf_copy_partial(p, c->req + c->rlen, n, 0);
    pbuf_free(p);
    c->rlen = (uint16_t)(c->rlen + n);
    c->req[c->rlen] = 0;
    c->t_last = wc_plat_now_ms();

    /* hc_parse() writes terminators in place, so only call it once the
     * headers and the whole body have arrived. */
    char *end = strstr(c->req, "\r\n\r\n");
    if (end) {
        uint32_t hdr_len = (uint32_t)(end - c->req) + 4;
        long clen = 0;
        /* find Content-Length without modifying the buffer */
        const char *h = c->req;
        while ((h = strstr(h, "\r\n")) != NULL && h < end) {
            h += 2;
            if (ci_prefix(h, "content-length:")) {
                const char *v = h + 15;
                while (*v == ' ') v++;
                while (*v >= '0' && *v <= '9' && clen < 100000) clen = clen * 10 + (*v++ - '0');
            }
        }
        if (hdr_len + (uint32_t)clen > WC_REQ_MAX) {
            hc_error(c, 413, "request too large");
            return ERR_OK;
        }
        if (c->rlen < hdr_len + (uint32_t)clen) return ERR_OK;   /* wait body */
        hc_parse(c);
    } else if (c->rlen >= WC_REQ_MAX) {
        hc_error(c, 413, "request too large");
    }
    return ERR_OK;
}

static err_t hc_sent_cb(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    struct hconn *c = (struct hconn *)arg;
    (void)pcb; (void)len;
    if (c && c->state == HC_SEND) {
        c->t_last = wc_plat_now_ms();
        hc_push(c);
    }
    return ERR_OK;
}

static void hc_err_cb(void *arg, err_t err)
{
    struct hconn *c = (struct hconn *)arg;
    (void)err;
    if (c) {                       /* pcb already freed by lwIP */
        c->pcb = NULL;
        c->state = HC_FREE;
    }
}

static err_t hc_poll_cb(void *arg, struct tcp_pcb *pcb)
{
    struct hconn *c = (struct hconn *)arg;
    if (!c) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    if (c->state == HC_CLOSING) {
        if (tcp_close(pcb) == ERR_OK) {
            hc_free(c);
            return ERR_OK;
        }
        hc_abort(c);
        return ERR_ABRT;
    }
    if (c->state == HC_SEND) hc_push(c);
    if (c->state != HC_FREE && wc_plat_now_ms() - c->t_last > WC_CONN_TIMEOUT) {
        hc_abort(c);
        return ERR_ABRT;
    }
    return ERR_OK;
}

static err_t hc_accept_cb(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || !pcb) return ERR_VAL;
    struct hconn *c = NULL;
    for (int i = 0; i < WC_HTTP_CONNS; i++) {
        if (s_conns[i].state == HC_FREE) { c = &s_conns[i]; break; }
    }
    if (!c) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    c->state = HC_RECV;
    c->pcb = pcb;
    c->rlen = 0;
    c->req[0] = 0;
    c->t_last = wc_plat_now_ms();
    tcp_setprio(pcb, TCP_PRIO_MIN);
    tcp_arg(pcb, c);
    tcp_recv(pcb, hc_recv_cb);
    tcp_sent(pcb, hc_sent_cb);
    tcp_err(pcb, hc_err_cb);
    tcp_poll(pcb, hc_poll_cb, 4);              /* every 2 s */
    return ERR_OK;
}

int wc_http_init(void)
{
    struct tcp_pcb *pcb = tcp_new();
    if (!pcb) return -1;
    if (tcp_bind(pcb, IP_ADDR_ANY, WEBCFG_HTTP_PORT) != ERR_OK) {
        tcp_close(pcb);
        return -1;
    }
    s_listen = tcp_listen_with_backlog(pcb, 4);
    if (!s_listen) return -1;
    tcp_accept(s_listen, hc_accept_cb);
    return 0;
}

void wc_http_poll(void)
{
    uint32_t now = wc_plat_now_ms();
    for (int i = 0; i < WC_HTTP_CONNS; i++) {
        struct hconn *c = &s_conns[i];
        if (c->state != HC_FREE && c->pcb && now - c->t_last > WC_CONN_TIMEOUT + 5000u) {
            hc_abort(c);
        }
    }
}

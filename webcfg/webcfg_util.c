/*
 * webcfg_util.c - hashing, encodings and a tiny JSON writer/reader.
 * No dynamic allocation, no printf dependency (the target libc is minimal).
 */
#include <string.h>
#include "webcfg_util.h"

/* ========================================================================== */
/* CRC16/MODBUS                                                               */
/* ========================================================================== */
uint16_t wc_crc16(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint16_t crc = 0xFFFF;
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

/* ========================================================================== */
/* SHA-256 (FIPS 180-4)                                                       */
/* ========================================================================== */
static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(wc_sha256_ctx *c, const uint8_t *p)
{
    uint32_t w[64], a, b, cc, d, e, f, g, h, t1, t2;
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
               ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->state[0]; b = c->state[1]; cc = c->state[2]; d = c->state[3];
    e = c->state[4]; f = c->state[5]; g = c->state[6]; h = c->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t S0 = ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22);
        uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
        t1 = h + S1 + ch + K256[i] + w[i];
        t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->state[0] += a; c->state[1] += b; c->state[2] += cc; c->state[3] += d;
    c->state[4] += e; c->state[5] += f; c->state[6] += g; c->state[7] += h;
}

void wc_sha256_init(wc_sha256_ctx *c)
{
    static const uint32_t iv[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };
    memcpy(c->state, iv, sizeof(iv));
    c->bitlen = 0;
    c->buflen = 0;
}

void wc_sha256_update(wc_sha256_ctx *c, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len--) {
        c->buf[c->buflen++] = *p++;
        if (c->buflen == 64) {
            sha256_block(c, c->buf);
            c->bitlen += 512;
            c->buflen = 0;
        }
    }
}

void wc_sha256_final(wc_sha256_ctx *c, uint8_t out[32])
{
    uint64_t bits = c->bitlen + (uint64_t)c->buflen * 8;
    uint32_t i = c->buflen;
    c->buf[i++] = 0x80;
    if (i > 56) {
        while (i < 64) c->buf[i++] = 0;
        sha256_block(c, c->buf);
        i = 0;
    }
    while (i < 56) c->buf[i++] = 0;
    for (int k = 7; k >= 0; k--) c->buf[i++] = (uint8_t)(bits >> (8 * k));
    sha256_block(c, c->buf);
    for (int k = 0; k < 8; k++) {
        out[4 * k]     = (uint8_t)(c->state[k] >> 24);
        out[4 * k + 1] = (uint8_t)(c->state[k] >> 16);
        out[4 * k + 2] = (uint8_t)(c->state[k] >> 8);
        out[4 * k + 3] = (uint8_t)(c->state[k]);
    }
}

void wc_sha256(const void *data, size_t len, uint8_t out[32])
{
    wc_sha256_ctx c;
    wc_sha256_init(&c);
    wc_sha256_update(&c, data, len);
    wc_sha256_final(&c, out);
}

/* ========================================================================== */
/* Encodings                                                                  */
/* ========================================================================== */
static int b64val(char ch)
{
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

int wc_base64_decode(const char *in, size_t inlen, uint8_t *out, size_t outsz)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < inlen; i++) {
        char ch = in[i];
        if (ch == '=') break;
        int v = b64val(ch);
        if (v < 0) return -1;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= outsz) return -1;
            out[o++] = (uint8_t)(acc >> bits);
        }
    }
    return (int)o;
}

void wc_hex_encode(const uint8_t *in, size_t len, char *out)
{
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i]     = hx[in[i] >> 4];
        out[2 * i + 1] = hx[in[i] & 15];
    }
    out[2 * len] = 0;
}

static int hexval(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

int wc_hex_decode(const char *in, uint8_t *out, size_t outlen)
{
    for (size_t i = 0; i < outlen; i++) {
        int h = hexval(in[2 * i]), l;
        if (h < 0) return -1;
        l = hexval(in[2 * i + 1]);
        if (l < 0) return -1;
        out[i] = (uint8_t)((h << 4) | l);
    }
    return in[2 * outlen] == 0 ? 0 : -1;
}

int wc_ip_parse(const char *s, uint8_t ip[4])
{
    for (int i = 0; i < 4; i++) {
        int v = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            if (v > 255 || ++digits > 3) return -1;
            s++;
        }
        if (digits == 0) return -1;
        ip[i] = (uint8_t)v;
        if (i < 3) {
            if (*s != '.') return -1;
            s++;
        }
    }
    return *s == 0 ? 0 : -1;
}

static size_t utoa_dec(unsigned long v, char *out)
{
    char tmp[24];
    size_t n = 0, i;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < sizeof(tmp));
    for (i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
    return n;
}

void wc_ip_format(const uint8_t ip[4], char out[16])
{
    size_t o = 0;
    for (int i = 0; i < 4; i++) {
        o += utoa_dec(ip[i], out + o);
        if (i < 3) out[o++] = '.';
    }
    out[o] = 0;
}

int wc_streq_ct(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

/* ========================================================================== */
/* JSON writer                                                                */
/* ========================================================================== */
void wc_jw_init(wc_jw *w, char *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->need_comma = 0;
    w->overflow = 0;
    if (cap) buf[0] = 0;
}

static void jw_putc(wc_jw *w, char ch)
{
    if (w->len + 1 < w->cap) {
        w->buf[w->len++] = ch;
        w->buf[w->len] = 0;
    } else {
        w->overflow = 1;
    }
}

void wc_jw_raw(wc_jw *w, const char *s)
{
    while (*s) jw_putc(w, *s++);
}

static void jw_escaped(wc_jw *w, const char *s, size_t n)
{
    static const char hx[] = "0123456789abcdef";
    jw_putc(w, '"');
    for (size_t i = 0; i < n && s[i]; i++) {
        unsigned char ch = (unsigned char)s[i];
        switch (ch) {
        case '"':  jw_putc(w, '\\'); jw_putc(w, '"'); break;
        case '\\': jw_putc(w, '\\'); jw_putc(w, '\\'); break;
        case '\n': jw_putc(w, '\\'); jw_putc(w, 'n'); break;
        case '\r': jw_putc(w, '\\'); jw_putc(w, 'r'); break;
        case '\t': jw_putc(w, '\\'); jw_putc(w, 't'); break;
        default:
            if (ch < 0x20) {
                wc_jw_raw(w, "\\u00");
                jw_putc(w, hx[ch >> 4]);
                jw_putc(w, hx[ch & 15]);
            } else {
                jw_putc(w, (char)ch);
            }
        }
    }
    jw_putc(w, '"');
}

static void jw_key(wc_jw *w, const char *key)
{
    if (w->need_comma) jw_putc(w, ',');
    if (key) {
        jw_escaped(w, key, (size_t)-1);
        jw_putc(w, ':');
    }
    w->need_comma = 1;
}

void wc_jw_obj_begin(wc_jw *w, const char *key) { jw_key(w, key); jw_putc(w, '{'); w->need_comma = 0; }
void wc_jw_obj_end(wc_jw *w)                    { jw_putc(w, '}'); w->need_comma = 1; }
void wc_jw_arr_begin(wc_jw *w, const char *key) { jw_key(w, key); jw_putc(w, '['); w->need_comma = 0; }
void wc_jw_arr_end(wc_jw *w)                    { jw_putc(w, ']'); w->need_comma = 1; }

void wc_jw_strn(wc_jw *w, const char *key, const char *val, size_t n)
{
    jw_key(w, key);
    jw_escaped(w, val ? val : "", n);
}

void wc_jw_str(wc_jw *w, const char *key, const char *val)
{
    wc_jw_strn(w, key, val, (size_t)-1);
}

void wc_jw_int(wc_jw *w, const char *key, long val)
{
    char tmp[24];
    jw_key(w, key);
    if (val < 0) {
        jw_putc(w, '-');
        utoa_dec((unsigned long)(-(val + 1)) + 1u, tmp);
    } else {
        utoa_dec((unsigned long)val, tmp);
    }
    wc_jw_raw(w, tmp);
}

void wc_jw_uint(wc_jw *w, const char *key, unsigned long val)
{
    char tmp[24];
    jw_key(w, key);
    utoa_dec(val, tmp);
    wc_jw_raw(w, tmp);
}

void wc_jw_bool(wc_jw *w, const char *key, int val)
{
    jw_key(w, key);
    wc_jw_raw(w, val ? "true" : "false");
}

void wc_jw_mac(wc_jw *w, const char *key, const uint8_t mac[6])
{
    static const char hx[] = "0123456789ABCDEF";
    char tmp[18];
    for (int i = 0; i < 6; i++) {
        tmp[3 * i]     = hx[mac[i] >> 4];
        tmp[3 * i + 1] = hx[mac[i] & 15];
        tmp[3 * i + 2] = (i < 5) ? ':' : 0;
    }
    wc_jw_str(w, key, tmp);
}

void wc_jw_ip(wc_jw *w, const char *key, const uint8_t ip[4])
{
    char tmp[16];
    wc_ip_format(ip, tmp);
    wc_jw_str(w, key, tmp);
}

void wc_jw_hex(wc_jw *w, const char *key, const uint8_t *data, size_t len)
{
    char tmp[2 * 64 + 1];
    if (len > 64) len = 64;
    wc_hex_encode(data, len, tmp);
    wc_jw_str(w, key, tmp);
}

/* ========================================================================== */
/* JSON reader - a small jsmn-style tokenizer                                 */
/* ========================================================================== */
static int jr_alloc(wc_jr *r, uint8_t type, size_t start)
{
    if (r->ntok >= WC_JR_MAX_TOK) return -1;
    wc_jtok *t = &r->tok[r->ntok];
    t->type = type;
    t->start = (uint16_t)start;
    t->end = 0;
    t->size = 0;
    return r->ntok++;
}

/* Parses value at *pos, returns token index or -1. Recursive, depth limited. */
static int jr_value(wc_jr *r, size_t *pos, int depth);

static void jr_ws(const wc_jr *r, size_t *pos)
{
    while (*pos < r->len) {
        char ch = r->js[*pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') (*pos)++;
        else break;
    }
}

static int jr_string(wc_jr *r, size_t *pos)
{
    size_t p = *pos + 1;               /* skip opening quote */
    int idx = jr_alloc(r, WC_JT_STR, p);
    if (idx < 0) return -1;
    while (p < r->len) {
        char ch = r->js[p];
        if (ch == '"') {
            r->tok[idx].end = (uint16_t)p;
            *pos = p + 1;
            return idx;
        }
        if (ch == '\\') {
            p++;
            if (p >= r->len) return -1;
        } else if ((unsigned char)ch < 0x20) {
            return -1;
        }
        p++;
    }
    return -1;
}

static int jr_prim(wc_jr *r, size_t *pos)
{
    size_t p = *pos;
    int idx = jr_alloc(r, WC_JT_PRIM, p);
    if (idx < 0) return -1;
    while (p < r->len) {
        char ch = r->js[p];
        if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' ||
            ch == '\r' || ch == '\n') break;
        if ((unsigned char)ch < 0x20 || ch == '"' || ch == '{' || ch == '[') return -1;
        p++;
    }
    if (p == *pos) return -1;
    r->tok[idx].end = (uint16_t)p;
    *pos = p;
    return idx;
}

static int jr_container(wc_jr *r, size_t *pos, int depth, int is_obj)
{
    int idx = jr_alloc(r, is_obj ? WC_JT_OBJ : WC_JT_ARR, *pos);
    if (idx < 0 || depth > 4) return -1;
    (*pos)++;
    jr_ws(r, pos);
    if (*pos < r->len && r->js[*pos] == (is_obj ? '}' : ']')) {
        (*pos)++;
        r->tok[idx].end = (uint16_t)*pos;
        return idx;
    }
    for (;;) {
        jr_ws(r, pos);
        if (is_obj) {
            if (*pos >= r->len || r->js[*pos] != '"') return -1;
            if (jr_string(r, pos) < 0) return -1;
            jr_ws(r, pos);
            if (*pos >= r->len || r->js[*pos] != ':') return -1;
            (*pos)++;
            jr_ws(r, pos);
        }
        if (jr_value(r, pos, depth + 1) < 0) return -1;
        r->tok[idx].size++;
        jr_ws(r, pos);
        if (*pos >= r->len) return -1;
        if (r->js[*pos] == ',') { (*pos)++; continue; }
        if (r->js[*pos] == (is_obj ? '}' : ']')) {
            (*pos)++;
            r->tok[idx].end = (uint16_t)*pos;
            return idx;
        }
        return -1;
    }
}

static int jr_value(wc_jr *r, size_t *pos, int depth)
{
    jr_ws(r, pos);
    if (*pos >= r->len) return -1;
    switch (r->js[*pos]) {
    case '{': return jr_container(r, pos, depth, 1);
    case '[': return jr_container(r, pos, depth, 0);
    case '"': return jr_string(r, pos);
    default:  return jr_prim(r, pos);
    }
}

int wc_jr_parse(wc_jr *r, const char *js, size_t len)
{
    size_t pos = 0;
    r->js = js;
    r->len = len > 0xFFF0 ? 0xFFF0 : len;
    r->ntok = 0;
    if (jr_value(r, &pos, 0) != 0 || r->tok[0].type != WC_JT_OBJ) return -1;
    jr_ws(r, &pos);
    return pos == r->len ? 0 : -1;
}

/* index of the token following token i including all its children */
static int jr_skip(const wc_jr *r, int i)
{
    /* Tokens are stored in document order: every child of token i starts
     * before i's end, and the next sibling key starts after it. */
    int j = i + 1;
    while (j < r->ntok && r->tok[j].start < r->tok[i].end) j++;
    return j;
}

int wc_jr_find(const wc_jr *r, const char *key)
{
    size_t klen = strlen(key);
    int i = 1;
    while (i < r->ntok) {
        const wc_jtok *k = &r->tok[i];
        if (k->type != WC_JT_STR || i + 1 >= r->ntok) return -1;
        if ((size_t)(k->end - k->start) == klen &&
            memcmp(r->js + k->start, key, klen) == 0) {
            return i + 1;
        }
        i = jr_skip(r, i + 1);
    }
    return -1;
}

int wc_jr_has(const wc_jr *r, const char *key)
{
    return wc_jr_find(r, key) >= 0;
}

static int hex4(const char *p, uint32_t *out)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hexval(p[i]);
        if (h < 0) return -1;
        v = (v << 4) | (uint32_t)h;
    }
    *out = v;
    return 0;
}

int wc_jr_str(const wc_jr *r, const char *key, char *out, size_t outsz)
{
    int i = wc_jr_find(r, key);
    if (i < 0 || r->tok[i].type != WC_JT_STR || outsz == 0) return -1;
    size_t o = 0, e = r->tok[i].end;
    for (size_t p = r->tok[i].start; p < e; p++) {
        char ch = r->js[p];
        if (ch != '\\') {
            if (o + 1 >= outsz) return -1;
            out[o++] = ch;
            continue;
        }
        p++;
        ch = r->js[p];
        if (ch != 'u') {
            switch (ch) {
            case 'n': ch = '\n'; break;
            case 't': ch = '\t'; break;
            case 'r': ch = '\r'; break;
            case 'b': ch = '\b'; break;
            case 'f': ch = '\f'; break;
            default: break;              /* \" \\ \/ */
            }
            if (o + 1 >= outsz) return -1;
            out[o++] = ch;
            continue;
        }
        /* \uXXXX, with UTF-16 surrogate pairs, encoded as UTF-8 */
        uint32_t cp, lo;
        if (p + 4 >= e || hex4(r->js + p + 1, &cp)) return -1;
        p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (p + 6 >= e || r->js[p + 1] != '\\' || r->js[p + 2] != 'u' ||
                hex4(r->js + p + 3, &lo) || lo < 0xDC00 || lo > 0xDFFF) return -1;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            p += 6;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return -1;
        }
        if (cp == 0) return -1;
        uint8_t u[4];
        size_t n;
        if (cp < 0x80)        { u[0] = (uint8_t)cp; n = 1; }
        else if (cp < 0x800)  { u[0] = (uint8_t)(0xC0 | (cp >> 6)); u[1] = (uint8_t)(0x80 | (cp & 0x3F)); n = 2; }
        else if (cp < 0x10000){ u[0] = (uint8_t)(0xE0 | (cp >> 12)); u[1] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
                                u[2] = (uint8_t)(0x80 | (cp & 0x3F)); n = 3; }
        else                  { u[0] = (uint8_t)(0xF0 | (cp >> 18)); u[1] = (uint8_t)(0x80 | ((cp >> 12) & 0x3F));
                                u[2] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F)); u[3] = (uint8_t)(0x80 | (cp & 0x3F)); n = 4; }
        if (o + n >= outsz) return -1;
        memcpy(out + o, u, n);
        o += n;
    }
    out[o] = 0;
    return 0;
}

static int jr_tok_long(const wc_jr *r, int i, long *out)
{
    if (i < 0 || r->tok[i].type != WC_JT_PRIM) return -1;
    size_t p = r->tok[i].start, e = r->tok[i].end;
    int neg = 0;
    long v = 0;
    if (p < e && r->js[p] == '-') { neg = 1; p++; }
    if (p >= e) return -1;
    for (; p < e; p++) {
        char ch = r->js[p];
        if (ch < '0' || ch > '9') return -1;
        if (v > 100000000L) return -1;
        v = v * 10 + (ch - '0');
    }
    *out = neg ? -v : v;
    return 0;
}

int wc_jr_long(const wc_jr *r, const char *key, long *out)
{
    return jr_tok_long(r, wc_jr_find(r, key), out);
}

int wc_jr_bool(const wc_jr *r, const char *key, int *out)
{
    int i = wc_jr_find(r, key);
    if (i < 0 || r->tok[i].type != WC_JT_PRIM) return -1;
    size_t n = r->tok[i].end - r->tok[i].start;
    const char *s = r->js + r->tok[i].start;
    if (n == 4 && memcmp(s, "true", 4) == 0)  { *out = 1; return 0; }
    if (n == 5 && memcmp(s, "false", 5) == 0) { *out = 0; return 0; }
    long v;
    if (jr_tok_long(r, i, &v) == 0) { *out = v != 0; return 0; }
    return -1;
}

int wc_jr_long_array(const wc_jr *r, const char *key, long *out, int max)
{
    int i = wc_jr_find(r, key);
    if (i < 0 || r->tok[i].type != WC_JT_ARR) return -1;
    int n = r->tok[i].size;
    if (n > max) return -1;
    for (int k = 0; k < n; k++) {
        if (jr_tok_long(r, i + 1 + k, &out[k]) != 0) return -1;
    }
    return n;
}

/*
 * webcfg_util.h - small self-contained helpers (no libc allocation).
 */
#ifndef WEBCFG_UTIL_H
#define WEBCFG_UTIL_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- hashing ------------------------------------------------------------- */
uint16_t wc_crc16(const void *data, size_t len);          /* CRC16/MODBUS    */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  buf[64];
    uint32_t buflen;
} wc_sha256_ctx;

void wc_sha256_init(wc_sha256_ctx *c);
void wc_sha256_update(wc_sha256_ctx *c, const void *data, size_t len);
void wc_sha256_final(wc_sha256_ctx *c, uint8_t out[32]);
void wc_sha256(const void *data, size_t len, uint8_t out[32]);

/* ---- encodings ----------------------------------------------------------- */
/* returns decoded length or -1 */
int  wc_base64_decode(const char *in, size_t inlen, uint8_t *out, size_t outsz);
void wc_hex_encode(const uint8_t *in, size_t len, char *out);   /* 2*len+1  */
int  wc_hex_decode(const char *in, uint8_t *out, size_t outlen); /* 0 = ok  */
int  wc_ip_parse(const char *s, uint8_t ip[4]);                 /* 0 = ok  */
void wc_ip_format(const uint8_t ip[4], char out[16]);
int  wc_streq_ct(const uint8_t *a, const uint8_t *b, size_t n); /* const time */

/* ---- JSON writer ------------------------------------------------------------ */
typedef struct {
    char   *buf;
    size_t  cap;
    size_t  len;
    int     need_comma;
    int     overflow;
} wc_jw;

void wc_jw_init(wc_jw *w, char *buf, size_t cap);
void wc_jw_raw(wc_jw *w, const char *s);
void wc_jw_obj_begin(wc_jw *w, const char *key);   /* key NULL for root/array */
void wc_jw_obj_end(wc_jw *w);
void wc_jw_arr_begin(wc_jw *w, const char *key);
void wc_jw_arr_end(wc_jw *w);
void wc_jw_str(wc_jw *w, const char *key, const char *val);
void wc_jw_strn(wc_jw *w, const char *key, const char *val, size_t n);
void wc_jw_int(wc_jw *w, const char *key, long val);
void wc_jw_uint(wc_jw *w, const char *key, unsigned long val);
void wc_jw_bool(wc_jw *w, const char *key, int val);
void wc_jw_mac(wc_jw *w, const char *key, const uint8_t mac[6]);
void wc_jw_ip(wc_jw *w, const char *key, const uint8_t ip[4]);
void wc_jw_hex(wc_jw *w, const char *key, const uint8_t *data, size_t len);

/* ---- JSON reader (flat objects, arrays of numbers) -------------------------- */
#define WC_JR_MAX_TOK 96

enum { WC_JT_NONE, WC_JT_OBJ, WC_JT_ARR, WC_JT_STR, WC_JT_PRIM };

typedef struct {
    uint8_t  type;
    uint16_t start, end;   /* [start,end) in the source text               */
    uint16_t size;         /* children count for objects / arrays          */
} wc_jtok;

typedef struct {
    const char *js;
    size_t      len;
    wc_jtok     tok[WC_JR_MAX_TOK];
    int         ntok;
} wc_jr;

int  wc_jr_parse(wc_jr *r, const char *js, size_t len);   /* 0 = ok         */
/* returns the token index of key's value in the root object, or -1 */
int  wc_jr_find(const wc_jr *r, const char *key);
int  wc_jr_has(const wc_jr *r, const char *key);
/* getters return 0 on success, -1 if missing or wrong type */
int  wc_jr_str(const wc_jr *r, const char *key, char *out, size_t outsz);
int  wc_jr_long(const wc_jr *r, const char *key, long *out);
int  wc_jr_bool(const wc_jr *r, const char *key, int *out);
/* array of integers; returns count or -1 */
int  wc_jr_long_array(const wc_jr *r, const char *key, long *out, int max);

#ifdef __cplusplus
}
#endif

#endif /* WEBCFG_UTIL_H */

/*
 * webcfg_api.c - JSON API behind /api/.
 *
 *   GET  /api/status          live status (node, network, radio, stations)
 *   GET  /api/config          radio + network + system settings
 *   POST /api/radio           change radio settings (saved, applied by reboot)
 *   POST /api/network         change addressing / node name (applied live)
 *   POST /api/system          role lock
 *   POST /api/password        {"old":..,"new":..}
 *   POST /api/keygen          {"phrase":..} -> {"key": 64 hex}
 *   POST /api/pair            {"start":true|false}
 *   GET  /api/nodes           nodes discovered on the bridged network
 *   POST /api/nodes           ask every node to announce itself now
 *   POST /api/reboot
 *   POST /api/factory         {"confirm":"RESET"}
 *   GET  /api/align           compact link quality (antenna alignment, 0.5 s)
 *   GET  /api/history         15 min of samples (base64 packed)
 *   POST /api/scan            start a site survey (station role)
 *   GET  /api/scan            access points found
 *   GET  /api/noise           background noise per channel (ACS)
 *   POST /api/noise           run a new noise measurement (retunes the radio)
 *   POST /api/sta             {"mac":..,"action":"unpair"|"disconnect"}
 *   POST /api/group           {"targets":["ip",..],"radio":{..}} push to nodes
 *   GET  /api/group           progress of the last group push
 *   POST /api/diag            {"type":"ping"|"trace"|"stop","host":..,"count":..,"size":..}
 *   GET  /api/diag            progress / result of the ping or traceroute
 */
#include <string.h>
#include "webcfg_int.h"

#define F_FREQ_MIN 7300     /* 730.0 MHz  (x10) */
#define F_FREQ_MAX 10800    /* 1080.0 MHz (x10) */

static const char *role_name(uint8_t r)
{
    switch (r) {
    case WC_ROLE_STA:      return "sta";
    case WC_ROLE_AP:       return "ap";
    case WC_ROLE_GROUP:    return "group";
    case WC_ROLE_REPEATER: return "repeater";
    default:               return "?";
    }
}

static const char *state_name(uint8_t s)
{
    static const char *const names[] = {
        "idle", "pair_start", "pairing", "pair_done", "connect_start",
        "connecting", "connected", "disconnect", "scan_start", "scanning",
        "scan_done", "waiting_ap"
    };
    return s < sizeof(names) / sizeof(names[0]) ? names[s] : "?";
}

/* ========================================================================== */
/* authentication                                                             */
/* ========================================================================== */
static void pw_hash(const uint8_t salt[8], const char *pass, uint8_t out[32])
{
    wc_sha256_ctx c;
    wc_sha256_init(&c);
    wc_sha256_update(&c, salt, 8);
    wc_sha256_update(&c, pass, strlen(pass));
    wc_sha256_final(&c, out);
}

int wc_auth_check(const char *user, const char *pass)
{
    if (strcmp(user, "admin") != 0) return 0;
    if (!g_wc_store.pw_set) return strcmp(pass, "admin") == 0;
    uint8_t h[32];
    pw_hash(g_wc_store.pw_salt, pass, h);
    return wc_streq_ct(h, g_wc_store.pw_hash, 32);
}

void wc_auth_set(const char *pass)
{
    for (int i = 0; i < 8; i++) g_wc_store.pw_salt[i] = (uint8_t)wc_plat_rand();
    pw_hash(g_wc_store.pw_salt, pass, g_wc_store.pw_hash);
    g_wc_store.pw_set = 1;
    wc_core_store_commit();
}

/* ========================================================================== */
/* helpers                                                                    */
/* ========================================================================== */
static int ok_reply(wc_jw *w, int reboot)
{
    wc_jw_obj_begin(w, NULL);
    wc_jw_bool(w, "ok", 1);
    if (reboot) wc_jw_bool(w, "reboot", 1);
    wc_jw_obj_end(w);
    return 200;
}

static int err_reply(wc_jw *w, int code, const char *field, const char *msg)
{
    wc_jw_obj_begin(w, NULL);
    wc_jw_bool(w, "ok", 0);
    if (field) wc_jw_str(w, "field", field);
    wc_jw_str(w, "err", msg);
    wc_jw_obj_end(w);
    return code;
}

static void jw_freq(wc_jw *w, const char *key, unsigned v)
{
    wc_jw_uint(w, key, v);
}

/* ========================================================================== */
/* GET status                                                                 */
/* ========================================================================== */
static int api_status(wc_jw *w)
{
    struct wc_netinfo ni;
    static struct wc_status st;          /* task context: static saves stack */
    memset(&st, 0, sizeof(st));
    wc_core_netinfo(&ni);
    wc_plat_status(&st);

    wc_jw_obj_begin(w, NULL);
    wc_jw_obj_begin(w, "node");
    wc_jw_str(w, "name", g_wc_store.name);
    wc_jw_str(w, "version", WEBCFG_VERSION);
    wc_jw_str(w, "fw", wc_plat_fw_version());
    wc_jw_uint(w, "uptime", ni.uptime_s);
    wc_jw_mac(w, "mac", ni.base_mac);
    wc_jw_mac(w, "webmac", ni.mac);
    wc_jw_bool(w, "pw_default", !g_wc_store.pw_set);
    wc_jw_obj_end(w);

    wc_jw_obj_begin(w, "net");
    wc_jw_str(w, "mode", g_wc_store.ip_mode == WC_IP_STATIC ? "static" : "dhcp");
    wc_jw_ip(w, "ip", ni.ip);
    wc_jw_ip(w, "mask", ni.mask);
    wc_jw_ip(w, "gw", ni.gw);
    uint8_t dns[4];
    wc_diag_dns_server(dns);
    wc_jw_ip(w, "dns", dns);
    wc_jw_bool(w, "dhcp_bound", ni.dhcp_bound);
    wc_jw_bool(w, "fallback", ni.fallback);
    wc_jw_obj_end(w);

    wc_jw_obj_begin(w, "radio");
    wc_jw_bool(w, "valid", st.valid);
    wc_jw_str(w, "role", role_name(st.role));
    wc_jw_str(w, "state", state_name(st.state));
    jw_freq(w, "freq", st.freq);
    wc_jw_uint(w, "bw", st.bss_bw);
    wc_jw_int(w, "rssi", st.rssi);
    wc_jw_int(w, "evm", st.evm);
    wc_jw_uint(w, "sta_num", st.sta_num);
    wc_jw_bool(w, "connected", st.state == 6);
    if (st.agg_now >= 0) wc_jw_int(w, "agg_now", st.agg_now);
    wc_jw_obj_end(w);

    int t;
    if (wc_core_temp(&t) == 0) wc_jw_int(w, "temp", t);

    struct wc_mem m;
    uint32_t hmin, smin;
    if (wc_core_mem(&m, &hmin, &smin) == 0) {
        wc_jw_obj_begin(w, "mem");
        wc_jw_uint(w, "ram_total", m.ram_total);
        wc_jw_uint(w, "fw_static", m.fw_static);
        wc_jw_uint(w, "heap_total", m.heap_total);
        wc_jw_uint(w, "heap_free", m.heap_free);
        wc_jw_uint(w, "heap_min_free", hmin);
        wc_jw_uint(w, "rxbuf", m.rxbuf);
        wc_jw_uint(w, "skb_total", m.skb_total);
        wc_jw_uint(w, "skb_free", m.skb_free);
        wc_jw_uint(w, "skb_min_free", smin);
        wc_jw_obj_end(w);
    }

    wc_jw_arr_begin(w, "stations");
    for (int i = 0; i < st.sta_cnt && i < WC_MAX_STA; i++) {
        const struct wc_sta_status *s = &st.sta[i];
        uint8_t ip[4];
        memcpy(ip, &s->ip, 4);
        wc_jw_obj_begin(w, NULL);
        wc_jw_mac(w, "mac", s->mac);
        wc_jw_uint(w, "aid", s->aid);
        wc_jw_bool(w, "connected", s->connected);
        wc_jw_int(w, "rssi", s->rssi);
        wc_jw_int(w, "evm", s->evm);
        wc_jw_ip(w, "ip", ip);
        wc_jw_uint(w, "last_rx_ms", s->last_rx_ms);
        int32_t up = wc_core_sta_uptime(s->mac);
        if (up >= 0) wc_jw_uint(w, "uptime_s", (uint32_t)up);
        if (s->link_ok) {
            wc_jw_uint(w, "tx_mcs", s->tx_mcs);
            wc_jw_uint(w, "tx_bw", s->tx_bw);
            wc_jw_uint(w, "rx_mcs", s->rx_mcs);
            wc_jw_uint(w, "rx_bw", s->rx_bw);
            wc_jw_int(w, "snr", s->snr);
        }
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);

    wc_jw_obj_begin(w, "stats");
    wc_jw_uint(w, "tx", st.tot_tx);
    wc_jw_uint(w, "rx", st.tot_rx);
    wc_jw_uint(w, "tx_err", st.tx_err);
    wc_jw_uint(w, "rx_err", st.rx_err);
    wc_jw_uint(w, "tx_drop", st.tx_drop);
    wc_jw_uint(w, "rx_drop", st.rx_drop);
    wc_jw_obj_end(w);
    wc_jw_obj_end(w);
    return 200;
}

/* ========================================================================== */
/* GET config                                                                 */
/* ========================================================================== */
static int api_config(wc_jw *w)
{
    static struct wc_radio r;
    memset(&r, 0, sizeof(r));
    if (wc_plat_radio_get(&r) != 0) return err_reply(w, 500, NULL, "radio config unavailable");

    wc_jw_obj_begin(w, NULL);
    wc_jw_obj_begin(w, "radio");
    wc_jw_uint(w, "role", r.role);
    wc_jw_str(w, "ssid", r.ssid);
    wc_jw_bool(w, "encrypt", r.encrypt);
    wc_jw_hex(w, "key", r.key, WC_KEY_LEN);
    wc_jw_str(w, "r_ssid", r.r_ssid);
    wc_jw_bool(w, "r_encrypt", r.r_encrypt);
    wc_jw_hex(w, "r_key", r.r_key, WC_KEY_LEN);
    wc_jw_arr_begin(w, "chan_list");
    for (int i = 0; i < r.chan_cnt && i < WC_MAX_CHAN; i++) wc_jw_uint(w, NULL, r.chan_list[i]);
    wc_jw_arr_end(w);
    wc_jw_uint(w, "freq_start", r.freq_start);
    wc_jw_uint(w, "freq_end", r.freq_end);
    wc_jw_uint(w, "bss_bw", r.bss_bw);
    wc_jw_uint(w, "pri_chan", r.pri_chan);
    wc_jw_uint(w, "tx_power", r.tx_power);
    wc_jw_uint(w, "tx_mcs", r.tx_mcs);
    wc_jw_bool(w, "acs", r.acs_enable);
    wc_jw_bool(w, "super_pwr", r.super_pwr);
    wc_jw_uint(w, "beacon_int", r.beacon_int);
    wc_jw_uint(w, "dtim", r.dtim_period);
    wc_jw_uint(w, "heartbeat_int", r.heartbeat_int);
    wc_jw_uint(w, "ack_tmo", r.ack_tmo);
    wc_jw_uint(w, "agg_cnt", r.agg_cnt);
    wc_jw_uint(w, "bss_max_idle", r.bss_max_idle);
    wc_jw_bool(w, "ap_hide", r.ap_hide);
    wc_jw_bool(w, "roaming", r.roaming);
    wc_jw_bool(w, "isolation", r.cust_isolation);
    wc_jw_uint(w, "max_sta", r.max_sta);
    wc_jw_str(w, "country", r.country);
    wc_jw_bool(w, "only_paired", r.only_paired);
    wc_jw_uint(w, "mcast_mcs", r.mcast_mcs);
    wc_jw_uint(w, "mcast_bw", r.mcast_bw);
    wc_jw_uint(w, "mcast_dup", r.mcast_dup);
    wc_jw_bool(w, "mcast_clearch", r.mcast_clearch);
    wc_jw_bool(w, "mcast_to_ucast", r.mcast_to_ucast);
    wc_jw_arr_begin(w, "paired");
    for (int i = 0; i < r.paired_cnt && i < WC_MAX_STA; i++) wc_jw_mac(w, NULL, r.paired[i]);
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);

    wc_jw_obj_begin(w, "network");
    wc_jw_str(w, "name", g_wc_store.name);
    wc_jw_str(w, "ip_mode", g_wc_store.ip_mode == WC_IP_STATIC ? "static" : "dhcp");
    wc_jw_ip(w, "ip", g_wc_store.ip);
    wc_jw_ip(w, "mask", g_wc_store.mask);
    wc_jw_ip(w, "gw", g_wc_store.gw);
    wc_jw_ip(w, "dns", g_wc_store.dns);
    wc_jw_ip(w, "fb_ip", g_wc_store.fb_ip);
    wc_jw_ip(w, "fb_mask", g_wc_store.fb_mask);
    wc_jw_obj_end(w);

    wc_jw_obj_begin(w, "system");
    wc_jw_bool(w, "role_lock", g_wc_store.role_lock);
    wc_jw_uint(w, "key_mode", g_wc_store.key_mode);
    wc_jw_bool(w, "pw_default", !g_wc_store.pw_set);
    wc_jw_obj_end(w);
    wc_jw_obj_end(w);
    return 200;
}

/* ========================================================================== */
/* POST radio                                                                 */
/* ========================================================================== */
#define GET_RANGE(name, field, lo, hi)                                          \
    if (wc_jr_has(r, name)) {                                                   \
        long v_;                                                                \
        if (wc_jr_long(r, name, &v_) || v_ < (lo) || v_ > (hi))                 \
            return err_reply(w, 400, name, "out of range");                     \
        field = v_;                                                             \
    }

#define GET_BOOL(name, field)                                                   \
    if (wc_jr_has(r, name)) {                                                   \
        int b_;                                                                 \
        if (wc_jr_bool(r, name, &b_)) return err_reply(w, 400, name, "boolean expected"); \
        field = (uint8_t)(b_ ? 1 : 0);                                          \
    }

static int get_key(const wc_jr *r, wc_jw *w, const char *name, uint8_t key[WC_KEY_LEN], int *bad)
{
    char hx[2 * WC_KEY_LEN + 2];
    *bad = 0;
    if (!wc_jr_has(r, name)) return 0;
    if (wc_jr_str(r, name, hx, sizeof(hx)) || strlen(hx) != 2 * WC_KEY_LEN ||
        wc_hex_decode(hx, key, WC_KEY_LEN)) {
        *bad = err_reply(w, 400, name, "64 hexadecimal characters expected");
        return -1;
    }
    return 0;
}

static int api_radio(const wc_jr *r, wc_jw *w)
{
    static struct wc_radio c;
    int bad;
    memset(&c, 0, sizeof(c));
    if (wc_plat_radio_get(&c) != 0) return err_reply(w, 500, NULL, "radio config unavailable");

    GET_RANGE("role", c.role, WC_ROLE_STA, WC_ROLE_REPEATER);
    if (wc_jr_has(r, "ssid")) {
        if (wc_jr_str(r, "ssid", c.ssid, sizeof(c.ssid)) || !c.ssid[0])
            return err_reply(w, 400, "ssid", "1 to 32 bytes");
    }
    GET_BOOL("encrypt", c.encrypt);
    if (get_key(r, w, "key", c.key, &bad)) return bad;
    if (wc_jr_has(r, "r_ssid")) {
        if (wc_jr_str(r, "r_ssid", c.r_ssid, sizeof(c.r_ssid)))
            return err_reply(w, 400, "r_ssid", "0 to 32 bytes");
    }
    GET_BOOL("r_encrypt", c.r_encrypt);
    if (get_key(r, w, "r_key", c.r_key, &bad)) return bad;

    if (wc_jr_has(r, "chan_list")) {
        long ch[WC_MAX_CHAN];
        int n = wc_jr_long_array(r, "chan_list", ch, WC_MAX_CHAN);
        if (n < 0) return err_reply(w, 400, "chan_list", "up to 16 frequencies");
        for (int i = 0; i < n; i++) {
            if (ch[i] < F_FREQ_MIN || ch[i] > F_FREQ_MAX)
                return err_reply(w, 400, "chan_list", "frequency out of range (730-1080 MHz)");
            c.chan_list[i] = (uint16_t)ch[i];
        }
        c.chan_cnt = (uint8_t)n;
    }
    GET_RANGE("freq_start", c.freq_start, 0, F_FREQ_MAX);
    GET_RANGE("freq_end", c.freq_end, 0, F_FREQ_MAX);
    if (c.freq_start || c.freq_end) {
        if (c.freq_start < F_FREQ_MIN || c.freq_end <= c.freq_start)
            return err_reply(w, 400, "freq_start", "invalid frequency range");
    } else if (c.chan_cnt == 0) {
        return err_reply(w, 400, "chan_list", "at least one frequency or a range is required");
    }

    GET_RANGE("bss_bw", c.bss_bw, 1, 8);
    if (c.bss_bw != 1 && c.bss_bw != 2 && c.bss_bw != 4 && c.bss_bw != 8)
        return err_reply(w, 400, "bss_bw", "1, 2, 4 or 8 MHz");
    GET_RANGE("pri_chan", c.pri_chan, 0, 7);
    if (c.pri_chan >= c.bss_bw) c.pri_chan = 0;
    GET_RANGE("tx_power", c.tx_power, 1, 20);
    if (wc_jr_has(r, "tx_mcs")) {
        long v;
        if (wc_jr_long(r, "tx_mcs", &v) || !((v >= 0 && v <= 7) || v == 10 || v == 255))
            return err_reply(w, 400, "tx_mcs", "0-7, 10 or 255 (auto)");
        c.tx_mcs = (uint8_t)v;
    }
    GET_BOOL("acs", c.acs_enable);
    GET_BOOL("super_pwr", c.super_pwr);
    GET_RANGE("beacon_int", c.beacon_int, 20, 10000);
    GET_RANGE("dtim", c.dtim_period, 1, 255);
    GET_RANGE("heartbeat_int", c.heartbeat_int, 100, 60000);
    GET_RANGE("ack_tmo", c.ack_tmo, 0, 1000);
    GET_RANGE("agg_cnt", c.agg_cnt, 0, 64);
    GET_RANGE("bss_max_idle", c.bss_max_idle, 10, 3600);
    GET_BOOL("ap_hide", c.ap_hide);
    GET_BOOL("roaming", c.roaming);
    GET_BOOL("isolation", c.cust_isolation);
    if (wc_jr_has(r, "country")) {
        char cc[8];
        if (wc_jr_str(r, "country", cc, sizeof(cc)) || strlen(cc) > 3)
            return err_reply(w, 400, "country", "2 or 3 letter code");
        for (char *p = cc; *p; p++) {
            if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
            if (*p < 'A' || *p > 'Z') return err_reply(w, 400, "country", "letters only");
        }
        memset(c.country, 0, sizeof(c.country));
        strcpy(c.country, cc);
    }
    GET_BOOL("only_paired", c.only_paired);
    if (wc_jr_has(r, "mcast_mcs")) {
        long v;
        if (wc_jr_long(r, "mcast_mcs", &v) || !((v >= 0 && v <= 7) || v == 10 || v == 255))
            return err_reply(w, 400, "mcast_mcs", "0-7, 10 or 255 (default)");
        c.mcast_mcs = (uint8_t)v;
    }
    if (wc_jr_has(r, "mcast_bw")) {
        long v;
        if (wc_jr_long(r, "mcast_bw", &v) || !(v == 0 || v == 1 || v == 2 || v == 4 || v == 8))
            return err_reply(w, 400, "mcast_bw", "0 (BSS), 1, 2, 4 or 8 MHz");
        c.mcast_bw = (uint8_t)v;
    }
    GET_RANGE("mcast_dup", c.mcast_dup, 0, 7);
    GET_BOOL("mcast_clearch", c.mcast_clearch);
    GET_BOOL("mcast_to_ucast", c.mcast_to_ucast);
    if (c.encrypt) {
        int zero = 1;
        for (int i = 0; i < WC_KEY_LEN; i++) zero &= c.key[i] == 0;
        if (zero) return err_reply(w, 400, "key", "encryption enabled but key is empty");
    }

    if (wc_plat_radio_set(&c) != 0) return err_reply(w, 500, NULL, "saving failed");

    int apply = 1;
    if (wc_jr_has(r, "apply")) wc_jr_bool(r, "apply", &apply);
    if (apply) wc_core_schedule_reboot(1500);
    return ok_reply(w, apply);
}

/* ========================================================================== */
/* POST network                                                               */
/* ========================================================================== */
static int get_ip(const wc_jr *r, wc_jw *w, const char *name, uint8_t ip[4], int *bad)
{
    char s[20];
    *bad = 0;
    if (!wc_jr_has(r, name)) return 0;
    if (wc_jr_str(r, name, s, sizeof(s)) || wc_ip_parse(s, ip)) {
        *bad = err_reply(w, 400, name, "invalid IPv4 address");
        return -1;
    }
    return 0;
}

static int mask_valid(const uint8_t m[4])
{
    uint32_t v = ((uint32_t)m[0] << 24) | ((uint32_t)m[1] << 16) | ((uint32_t)m[2] << 8) | m[3];
    if (v == 0) return 0;
    uint32_t inv = ~v;
    return (inv & (inv + 1)) == 0;        /* contiguous ones */
}

static int api_network(const wc_jr *r, wc_jw *w)
{
    struct wc_store s = g_wc_store;
    int bad;
    if (wc_jr_has(r, "ip_mode")) {
        char m[8];
        if (wc_jr_str(r, "ip_mode", m, sizeof(m))) return err_reply(w, 400, "ip_mode", "dhcp or static");
        if (strcmp(m, "dhcp") == 0) s.ip_mode = WC_IP_DHCP;
        else if (strcmp(m, "static") == 0) s.ip_mode = WC_IP_STATIC;
        else return err_reply(w, 400, "ip_mode", "dhcp or static");
    }
    if (get_ip(r, w, "ip", s.ip, &bad)) return bad;
    if (get_ip(r, w, "mask", s.mask, &bad)) return bad;
    if (get_ip(r, w, "gw", s.gw, &bad)) return bad;
    if (get_ip(r, w, "dns", s.dns, &bad)) return bad;
    if (s.dns[0] >= 224) return err_reply(w, 400, "dns", "invalid address");
    if (get_ip(r, w, "fb_ip", s.fb_ip, &bad)) return bad;
    if (get_ip(r, w, "fb_mask", s.fb_mask, &bad)) return bad;
    if (!mask_valid(s.mask)) return err_reply(w, 400, "mask", "invalid netmask");
    if (!mask_valid(s.fb_mask)) return err_reply(w, 400, "fb_mask", "invalid netmask");
    if (s.ip_mode == WC_IP_STATIC && (s.ip[0] == 0 || s.ip[0] >= 224))
        return err_reply(w, 400, "ip", "invalid address");
    if (s.fb_ip[0] == 0 || s.fb_ip[0] >= 224) return err_reply(w, 400, "fb_ip", "invalid address");
    if (wc_jr_has(r, "name")) {
        char n[WC_NAME_LEN + 8];
        if (wc_jr_str(r, "name", n, sizeof(n)) || !n[0] || strlen(n) >= WC_NAME_LEN)
            return err_reply(w, 400, "name", "1 to 23 characters");
        for (char *p = n; *p; p++) {
            char ch = *p;
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '-'))
                return err_reply(w, 400, "name", "letters, digits and '-' only");
        }
        memset(s.name, 0, sizeof(s.name));
        strcpy(s.name, n);
    }
    g_wc_store = s;
    if (wc_core_store_commit() != 0) return err_reply(w, 500, NULL, "saving failed");
    wc_core_schedule_net_apply(800);
    return ok_reply(w, 0);
}

/* ========================================================================== */
/* ping / traceroute                                                          */
/* ========================================================================== */
static int api_diag_post(const wc_jr *r, wc_jw *w)
{
    char type[8], host[64];
    long count, size = 56, interval = 1000;
    if (wc_jr_str(r, "type", type, sizeof(type))) return err_reply(w, 400, "type", "ping, trace or stop");
    if (strcmp(type, "stop") == 0) { wc_diag_stop(); return ok_reply(w, 0); }
    int t = strcmp(type, "ping") == 0 ? WC_DIAG_PING : strcmp(type, "trace") == 0 ? WC_DIAG_TRACE : 0;
    if (!t) return err_reply(w, 400, "type", "ping, trace or stop");
    if (wc_jr_str(r, "host", host, sizeof(host)) || !host[0]) return err_reply(w, 400, "host", "1 to 63 characters");
    for (const char *p = host; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-'))
            return err_reply(w, 400, "host", "IPv4 address or host name");
    }
    if (host[0] == '.' || strstr(host, "..")) return err_reply(w, 400, "host", "IPv4 address or host name");
    count = t == WC_DIAG_TRACE ? 20 : 4;
    if (wc_jr_has(r, "count") && wc_jr_long(r, "count", &count)) return err_reply(w, 400, "count", "number");
    if (count < 1 || count > (t == WC_DIAG_TRACE ? 30 : 100)) return err_reply(w, 400, "count", "out of range");
    if (wc_jr_has(r, "size") && wc_jr_long(r, "size", &size)) return err_reply(w, 400, "size", "number");
    if (size < 0 || size > 1400) return err_reply(w, 400, "size", "0 to 1400 bytes");
    if (wc_jr_has(r, "interval") && wc_jr_long(r, "interval", &interval)) return err_reply(w, 400, "interval", "number");
    if (interval < 200 || interval > 10000) return err_reply(w, 400, "interval", "200 to 10000 ms");
    int e = wc_diag_start((uint8_t)t, host, (uint16_t)count, (uint16_t)size, (uint16_t)interval);
    if (e == -1) return err_reply(w, 409, NULL, "a test is already running");
    if (e) return err_reply(w, 500, NULL, "no resources");
    return ok_reply(w, 0);
}

static int api_diag_get(wc_jw *w)
{
    static const char *st[] = {"idle", "resolve", "run", "done", "error"};
    const struct wc_diag *d = wc_diag_state();
    wc_jw_obj_begin(w, NULL);
    wc_jw_str(w, "state", st[d->state < 5 ? d->state : 0]);
    wc_jw_str(w, "type", d->type == WC_DIAG_TRACE ? "trace" : "ping");
    wc_jw_str(w, "host", d->host);
    wc_jw_ip(w, "ip", d->ip);
    if (d->err[0]) wc_jw_str(w, "err", d->err);
    wc_jw_uint(w, "count", d->count);
    wc_jw_uint(w, "size", d->size);
    wc_jw_uint(w, "sent", d->sent);
    wc_jw_uint(w, "recv", d->recv);
    if (d->recv) {
        wc_jw_uint(w, "min", d->min);
        wc_jw_uint(w, "avg", d->sum / d->recv);
        wc_jw_uint(w, "max", d->max);
    }
    wc_jw_arr_begin(w, "res");
    for (int i = 0; i < d->nres; i++) {
        const struct wc_diag_res *x = &d->res[i];
        wc_jw_obj_begin(w, NULL);
        wc_jw_uint(w, "n", x->n);
        wc_jw_ip(w, "ip", x->ip);
        wc_jw_int(w, "ms", x->ms);
        if (x->ttl) wc_jw_uint(w, "ttl", x->ttl);
        if (x->reached) wc_jw_bool(w, "end", 1);
        if (x->unreach) wc_jw_uint(w, "unr", x->unreach - 1u);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);
    return 200;
}

/* ========================================================================== */
/* other endpoints                                                            */
/* ========================================================================== */
static int api_system(const wc_jr *r, wc_jw *w)
{
    int b;
    if (wc_jr_has(r, "role_lock")) {
        if (wc_jr_bool(r, "role_lock", &b)) return err_reply(w, 400, "role_lock", "boolean expected");
        g_wc_store.role_lock = (uint8_t)b;
    }
    if (wc_jr_has(r, "key_mode")) {
        long v;
        if (wc_jr_long(r, "key_mode", &v) || v < 0 || v > WEBCFG_KEY_OFF)
            return err_reply(w, 400, "key_mode", "0, 1 or 2");
        g_wc_store.key_mode = (uint8_t)v;
    }
    if (wc_core_store_commit() != 0) return err_reply(w, 500, NULL, "saving failed");
    return ok_reply(w, 0);
}

static int api_password(const wc_jr *r, wc_jw *w)
{
    char old[64], nw[64];
    if (wc_jr_str(r, "old", old, sizeof(old)) || wc_jr_str(r, "new", nw, sizeof(nw)))
        return err_reply(w, 400, NULL, "old and new password required");
    if (!wc_auth_check("admin", old)) return err_reply(w, 403, "old", "current password is wrong");
    size_t n = strlen(nw);
    if (n < 6 || n > 63) return err_reply(w, 400, "new", "6 to 63 characters");
    wc_auth_set(nw);
    memset(old, 0, sizeof(old));
    memset(nw, 0, sizeof(nw));
    return ok_reply(w, 0);
}

static int api_keygen(const wc_jr *r, wc_jw *w)
{
    char phrase[128];
    uint8_t key[32];
    if (wc_jr_str(r, "phrase", phrase, sizeof(phrase)) || strlen(phrase) < 8)
        return err_reply(w, 400, "phrase", "8 to 127 characters");
    wc_sha256(phrase, strlen(phrase), key);
    wc_jw_obj_begin(w, NULL);
    wc_jw_bool(w, "ok", 1);
    wc_jw_hex(w, "key", key, 32);
    wc_jw_obj_end(w);
    memset(phrase, 0, sizeof(phrase));
    return 200;
}

static int api_pair(const wc_jr *r, wc_jw *w)
{
    int start = 1;
    if (wc_jr_has(r, "start") && wc_jr_bool(r, "start", &start))
        return err_reply(w, 400, "start", "boolean expected");
    if (wc_plat_pair(start) != 0) return err_reply(w, 500, NULL, "pairing unavailable");
    return ok_reply(w, 0);
}

static int api_nodes(wc_jw *w)
{
    static struct wc_node nodes[WC_MAX_NODES + 1];
    int n = wc_core_nodes(nodes, WC_MAX_NODES + 1);
    wc_jw_obj_begin(w, NULL);
    wc_jw_arr_begin(w, "nodes");
    for (int i = 0; i < n; i++) {
        wc_jw_obj_begin(w, NULL);
        wc_jw_str(w, "name", nodes[i].name);
        wc_jw_mac(w, "mac", nodes[i].mac);
        wc_jw_ip(w, "ip", nodes[i].ip);
        wc_jw_str(w, "role", role_name(nodes[i].role));
        wc_jw_uint(w, "sta", nodes[i].sta);
        jw_freq(w, "freq", nodes[i].freq);
        wc_jw_str(w, "ver", nodes[i].ver);
        wc_jw_uint(w, "age_s", nodes[i].self ? 0 : nodes[i].seen_ms / 1000);
        wc_jw_bool(w, "self", nodes[i].self);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);
    return 200;
}

static int api_factory(const wc_jr *r, wc_jw *w)
{
    char c[16];
    if (wc_jr_str(r, "confirm", c, sizeof(c)) || strcmp(c, "RESET") != 0)
        return err_reply(w, 400, "confirm", "send {\"confirm\":\"RESET\"}");
    wc_core_schedule_factory(1500);
    return ok_reply(w, 1);
}

/* ========================================================================== */
/* v1.1: alignment, history, survey, noise, stations, group                   */
/* ========================================================================== */
static int api_align(wc_jw *w)
{
    static struct wc_status st;
    memset(&st, 0, sizeof(st));
    wc_plat_status(&st);
    wc_jw_obj_begin(w, NULL);
    wc_jw_str(w, "role", role_name(st.role));
    wc_jw_str(w, "state", state_name(st.state));
    wc_jw_bool(w, "connected", st.state == 6);
    wc_jw_uint(w, "freq", st.freq);
    wc_jw_arr_begin(w, "links");
    for (int i = 0; i < st.sta_cnt && i < WC_MAX_STA; i++) {
        wc_jw_obj_begin(w, NULL);
        wc_jw_mac(w, "mac", st.sta[i].mac);
        wc_jw_int(w, "rssi", st.sta[i].rssi);
        wc_jw_int(w, "evm", st.sta[i].evm);
        wc_jw_uint(w, "age", st.sta[i].last_rx_ms);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);
    return 200;
}

static void b64_put(wc_jw *w, const uint8_t *d, size_t n)
{
    static const char tb[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char q[5];
    q[4] = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)d[i] << 16;
        if (i + 1 < n) v |= (uint32_t)d[i + 1] << 8;
        if (i + 2 < n) v |= d[i + 2];
        q[0] = tb[(v >> 18) & 63];
        q[1] = tb[(v >> 12) & 63];
        q[2] = i + 1 < n ? tb[(v >> 6) & 63] : '=';
        q[3] = i + 2 < n ? tb[v & 63] : '=';
        wc_jw_raw(w, q);
    }
}

static int api_history(wc_jw *w)
{
    static struct wc_hist h[WC_HIST_N];
    static uint8_t pk[WC_HIST_N * 7];
    int n = wc_core_history(h, WC_HIST_N);
    for (int i = 0; i < n; i++) {           /* 7 bytes / sample, little endian */
        uint8_t *p = pk + 7 * i;
        p[0] = (uint8_t)h[i].rssi;
        p[1] = (uint8_t)h[i].evm;
        p[2] = (uint8_t)h[i].temp;
        p[3] = (uint8_t)(h[i].tx & 0xFF);
        p[4] = (uint8_t)(h[i].tx >> 8);
        p[5] = (uint8_t)(h[i].rx & 0xFF);
        p[6] = (uint8_t)(h[i].rx >> 8);
    }
    wc_jw_obj_begin(w, NULL);
    wc_jw_uint(w, "period_s", WC_HIST_MS / 1000);
    wc_jw_uint(w, "count", (unsigned long)n);
    wc_jw_str(w, "fmt", "rssi,evm,temp:int8;tx,rx:uint16le");
    wc_jw_raw(w, ",\"data\":\"");
    b64_put(w, pk, (size_t)n * 7);
    wc_jw_raw(w, "\"");
    wc_jw_obj_end(w);
    return 200;
}

static int api_scan_get(wc_jw *w)
{
    static struct wc_bss b[WC_MAX_BSS];
    int n = wc_plat_scan_list(b, WC_MAX_BSS);
    wc_jw_obj_begin(w, NULL);
    wc_jw_arr_begin(w, "bss");
    int trunc = 0;
    for (int i = 0; i < n; i++) {
        /* worst case per entry: 32-byte SSID fully \u-escaped (192) + rest (~170) */
        if (w->cap - w->len < 400) { trunc = 1; break; }
        wc_jw_obj_begin(w, NULL);
        wc_jw_str(w, "ssid", b[i].ssid);
        wc_jw_mac(w, "bssid", b[i].bssid);
        wc_jw_int(w, "signal", b[i].signal);
        wc_jw_uint(w, "freq", b[i].freq);
        wc_jw_uint(w, "bw", b[i].bss_bw);
        wc_jw_bool(w, "encrypt", b[i].encrypt);
        wc_jw_str(w, "country", b[i].country);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_bool(w, "truncated", trunc);
    wc_jw_obj_end(w);
    return 200;
}

static int api_noise_get(wc_jw *w)
{
    static struct wc_noise nz[WC_MAX_NOISE];
    int n = wc_plat_noise(nz, WC_MAX_NOISE);
    wc_jw_obj_begin(w, NULL);
    wc_jw_arr_begin(w, "chans");
    for (int i = 0; i < n; i++) {
        wc_jw_obj_begin(w, NULL);
        wc_jw_uint(w, "freq", nz[i].freq);
        wc_jw_int(w, "min", nz[i].min);
        wc_jw_int(w, "avg", nz[i].avg);
        wc_jw_int(w, "max", nz[i].max);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);
    return 200;
}

static int parse_mac_str(const char *s, uint8_t mac[6])
{
    for (int i = 0; i < 6; i++) {
        char hx[3] = {s[3 * i], s[3 * i + 1], 0};
        if (!hx[0] || !hx[1] || wc_hex_decode(hx, &mac[i], 1) != 0) return -1;
        if (i < 5 && s[3 * i + 2] != ':' && s[3 * i + 2] != '-') return -1;
    }
    return s[17] == 0 ? 0 : -1;
}

static int api_sta(const wc_jr *r, wc_jw *w)
{
    char ms[24], act[16];
    uint8_t mac[6];
    if (wc_jr_str(r, "mac", ms, sizeof(ms)) || parse_mac_str(ms, mac))
        return err_reply(w, 400, "mac", "MAC address expected");
    if (wc_jr_str(r, "action", act, sizeof(act)))
        return err_reply(w, 400, "action", "unpair or disconnect");
    int rc;
    if (strcmp(act, "unpair") == 0) rc = wc_plat_sta_unpair(mac);
    else if (strcmp(act, "disconnect") == 0) rc = wc_plat_sta_disconnect(mac);
    else return err_reply(w, 400, "action", "unpair or disconnect");
    if (rc != 0) return err_reply(w, 404, "mac", "station not found");
    return ok_reply(w, 0);
}

static int api_group_post(const wc_jr *r, const char *body, wc_jw *w, const char *auth)
{
    static uint8_t ips[WC_GROUP_MAX][4];
    int ti = wc_jr_find(r, "targets"), ri = wc_jr_find(r, "radio");
    if (ti < 0 || r->tok[ti].type != WC_JT_ARR) return err_reply(w, 400, "targets", "array of IPs expected");
    if (ri < 0 || r->tok[ri].type != WC_JT_OBJ) return err_reply(w, 400, "radio", "object expected");
    int n = r->tok[ti].size;
    if (n < 1 || n > WC_GROUP_MAX) return err_reply(w, 400, "targets", "1 to 12 nodes");
    for (int k = 0; k < n; k++) {
        const wc_jtok *t = &r->tok[ti + 1 + k];
        char s[20];
        size_t l = (size_t)(t->end - t->start);
        if (t->type != WC_JT_STR || l >= sizeof(s)) return err_reply(w, 400, "targets", "IP strings expected");
        memcpy(s, r->js + t->start, l);
        s[l] = 0;
        if (wc_ip_parse(s, ips[k])) return err_reply(w, 400, "targets", "invalid IP");
        if (!wc_core_node_known(ips[k])) return err_reply(w, 400, "targets", "not a discovered node");
    }
    if (!auth) return err_reply(w, 401, NULL, "no credentials");
    while (*auth == ' ') auth++;
    /* forward the "radio" object verbatim; the peers validate it themselves */
    const char *rb = body + r->tok[ri].start;
    uint32_t rl = (uint32_t)(r->tok[ri].end - r->tok[ri].start);
    int rc = wc_client_start((const uint8_t (*)[4])ips, n, auth, rb, rl);
    if (rc == -1) return err_reply(w, 409, NULL, "a group push is already running");
    if (rc) return err_reply(w, 400, NULL, "cannot start group push");
    return ok_reply(w, 0);
}

static int api_group_get(wc_jw *w)
{
    static struct wc_group_res res[WC_GROUP_MAX];
    int busy;
    int n = wc_client_status(res, WC_GROUP_MAX, &busy);
    wc_jw_obj_begin(w, NULL);
    wc_jw_bool(w, "busy", busy);
    wc_jw_arr_begin(w, "results");
    for (int i = 0; i < n; i++) {
        wc_jw_obj_begin(w, NULL);
        wc_jw_ip(w, "ip", res[i].ip);
        wc_jw_int(w, "code", res[i].code);
        wc_jw_obj_end(w);
    }
    wc_jw_arr_end(w);
    wc_jw_obj_end(w);
    return 200;
}

/* ========================================================================== */
int wc_api_handle(const char *method, const char *path,
                  const char *body, uint32_t blen, wc_jw *out, const char *auth)
{
    static wc_jr jr;                      /* task context only */
    int is_get = strcmp(method, "GET") == 0;

    if (is_get) {
        if (strcmp(path, "status") == 0) return api_status(out);
        if (strcmp(path, "config") == 0) return api_config(out);
        if (strcmp(path, "nodes") == 0)  return api_nodes(out);
        if (strcmp(path, "align") == 0)  return api_align(out);
        if (strcmp(path, "history") == 0) return api_history(out);
        if (strcmp(path, "scan") == 0)   return api_scan_get(out);
        if (strcmp(path, "noise") == 0)  return api_noise_get(out);
        if (strcmp(path, "group") == 0)  return api_group_get(out);
        if (strcmp(path, "diag") == 0)   return api_diag_get(out);
        return err_reply(out, 404, NULL, "unknown endpoint");
    }

    /* POST */
    const char *js = (blen && body) ? body : "{}";
    uint32_t jl = (blen && body) ? blen : 2;
    if (wc_jr_parse(&jr, js, jl) != 0) return err_reply(out, 400, NULL, "invalid JSON");

    if (strcmp(path, "radio") == 0)    return api_radio(&jr, out);
    if (strcmp(path, "network") == 0)  return api_network(&jr, out);
    if (strcmp(path, "system") == 0)   return api_system(&jr, out);
    if (strcmp(path, "password") == 0) return api_password(&jr, out);
    if (strcmp(path, "keygen") == 0)   return api_keygen(&jr, out);
    if (strcmp(path, "pair") == 0)     return api_pair(&jr, out);
    if (strcmp(path, "nodes") == 0)    { wc_core_disc_refresh(); return ok_reply(out, 0); }
    if (strcmp(path, "reboot") == 0)   { wc_core_schedule_reboot(1000); return ok_reply(out, 1); }
    if (strcmp(path, "factory") == 0)  return api_factory(&jr, out);
    if (strcmp(path, "sta") == 0)      return api_sta(&jr, out);
    if (strcmp(path, "group") == 0)    return api_group_post(&jr, js, out, auth);
    if (strcmp(path, "diag") == 0)     return api_diag_post(&jr, out);
    if (strcmp(path, "scan") == 0) {
        if (wc_plat_scan_start() != 0) return err_reply(out, 409, NULL, "scan only in station role");
        return ok_reply(out, 0);
    }
    if (strcmp(path, "noise") == 0) {
        if (wc_plat_acs_start() != 0) return err_reply(out, 500, NULL, "measurement unavailable");
        return ok_reply(out, 0);
    }
    return err_reply(out, 404, NULL, "unknown endpoint");
}

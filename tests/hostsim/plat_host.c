/*
 * plat_host.c - Linux test bench for the web configurator core.
 *
 * The "cable" is a TAP interface (tapw0, host side 10.99.0.1/24).
 * The "radio side" is simulated: frames sent over the air are counted, and an
 * optional fake remote node announcement can be injected.
 * Flash is a file (store.bin), radio config lives in memory.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/if_tun.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "webcfg_int.h"

static int             s_tap = -1;
static pthread_mutex_t s_irq = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t s_wm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  s_wc = PTHREAD_COND_INITIALIZER;
static int             s_wake;
static struct wc_radio s_radio;
static unsigned long   s_air_frames;
static const char     *s_store_path = "store.bin";
static int             s_pairing;
static int             s_air = -1;          /* UDP socket = simulated radio link */
static struct sockaddr_in s_peer;
static uint8_t         s_mac_last = 0x56;
int                    g_reboots;

uint32_t wc_plat_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000ull);
}

void wc_plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("[plat] ");
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
}

uint32_t wc_plat_rand(void) { return (uint32_t)random(); }

void wc_plat_base_mac(uint8_t mac[6])
{
    const uint8_t m[6] = {0x00, 0x1c, 0xc2, 0x12, 0x34, s_mac_last};
    memcpy(mac, m, 6);
}

const char *wc_plat_fw_version(void) { return "hostsim"; }

int wc_plat_wire_tx(const uint8_t *frame, uint32_t len)
{
    if (s_tap < 0) return 0;
    return write(s_tap, frame, len) == (ssize_t)len ? 0 : -1;
}

static int link_down(void)              /* WC_LINK_AT: radio link not up yet */
{
    static uint32_t t0;
    if (!t0) t0 = wc_plat_now_ms() ? wc_plat_now_ms() : 1;
    return getenv("WC_LINK_AT") && wc_plat_now_ms() - t0 < 1000u * (uint32_t)atoi(getenv("WC_LINK_AT"));
}

int wc_plat_air_tx(const uint8_t *frame, uint32_t len)
{
    s_air_frames++;
    if (s_air < 0 || link_down()) return 0;
    return sendto(s_air, frame, len, 0, (struct sockaddr *)&s_peer, sizeof(s_peer)) == (ssize_t)len ? 0 : -1;
}

uint32_t wc_plat_irq_save(void) { pthread_mutex_lock(&s_irq); return 0; }
void wc_plat_irq_restore(uint32_t f) { (void)f; pthread_mutex_unlock(&s_irq); }

void wc_plat_wakeup(void)
{
    pthread_mutex_lock(&s_wm);
    s_wake = 1;
    pthread_cond_signal(&s_wc);
    pthread_mutex_unlock(&s_wm);
}

void wc_plat_wait(uint32_t ms)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&s_wm);
    while (!s_wake) {
        if (pthread_cond_timedwait(&s_wc, &s_wm, &ts) == ETIMEDOUT) break;
    }
    s_wake = 0;
    pthread_mutex_unlock(&s_wm);
}

int wc_plat_store_load(struct wc_store *s)
{
    FILE *f = fopen(s_store_path, "rb");
    if (!f) return -1;
    size_t n = fread(s, 1, sizeof(*s), f);
    fclose(f);
    return n == sizeof(*s) ? 0 : -1;
}

int wc_plat_store_save(const struct wc_store *s)
{
    FILE *f = fopen(s_store_path, "wb");
    if (!f) return -1;
    fwrite(s, 1, sizeof(*s), f);
    fclose(f);
    return 0;
}

int wc_plat_radio_get(struct wc_radio *r) { *r = s_radio; return 0; }

int wc_plat_radio_set(const struct wc_radio *r)
{
    s_radio = *r;
    wc_plat_log("radio saved: role=%d ssid=%s ch0=%d cnt=%d bw=%d pwr=%d\n",
                r->role, r->ssid, r->chan_list[0], r->chan_cnt, r->bss_bw, r->tx_power);
    return 0;
}

int wc_plat_status(struct wc_status *st)
{
    memset(st, 0, sizeof(*st));
    st->valid = 1;
    st->role = s_radio.role;
    st->state = link_down() ? 2 : 6;
    st->bss_bw = s_radio.bss_bw;
    st->freq = s_radio.chan_list[0];
    st->rssi = -61;
    st->evm = -22;
    int nsta = getenv("WC_NSTA") ? atoi(getenv("WC_NSTA")) : 2;
    st->sta_num = (uint8_t)nsta;
    st->sta_cnt = (uint8_t)nsta;
    for (int i = 0; i < nsta; i++) {
        uint8_t mac[6] = {0x00, 0x1c, 0xc2, 0xaa, 0xbb, (uint8_t)(0x10 + i)};
        memcpy(st->sta[i].mac, mac, 6);
        st->sta[i].aid = (uint8_t)(i + 1);
        st->sta[i].connected = 1;
        st->sta[i].rssi = (int8_t)(-55 - 12 * i - (int)(random() % 5));
        st->sta[i].evm = (int8_t)(-25 + 4 * i);
        st->sta[i].ip = htonl(0xc0a8c8c8 + i);       /* 192.168.200.200+ : longest */
        st->sta[i].last_rx_ms = 4000000000u - i;
        st->sta[i].link_ok = 1;
        st->sta[i].tx_mcs = (uint8_t)(i ? 10 : 7);
        st->sta[i].tx_bw = 8;
        st->sta[i].rx_mcs = (uint8_t)(i ? 10 : 6);
        st->sta[i].rx_bw = 8;
        st->sta[i].snr = (int8_t)(i ? -128 : 31);
    }
    st->agg_now = s_radio.agg_cnt ? s_radio.agg_cnt : 8;
    static uint32_t tx = 1000, rx = 2000;
    tx += 50 + (uint32_t)(random() % 400); rx += 80 + (uint32_t)(random() % 600);
    st->tot_tx = tx; st->tot_rx = rx;
    st->tx_err = st->rx_err = st->tx_drop = st->rx_drop = 4000000002u;
    return 0;
}

int wc_plat_pair(int start) { s_pairing = start; wc_plat_log("pairing %d\n", start); return 0; }

static int s_unpaired[8];
int wc_plat_sta_unpair(const uint8_t mac[6])
{
    if (mac[5] < 0x10 || mac[5] > 0x17) return -1;
    s_unpaired[mac[5] - 0x10] = 1;
    wc_plat_log("unpair %02x\n", mac[5]);
    return 0;
}
int wc_plat_sta_disconnect(const uint8_t mac[6]) { return (mac[5] >= 0x10 && mac[5] <= 0x17) ? 0 : -1; }
int wc_plat_mem(struct wc_mem *m)
{
    memset(m, 0, sizeof(*m));
    m->ram_total = 720896; m->fw_static = 395284 + 7384 + 77576;
    m->heap_total = 59392; m->heap_free = 21000 + (uint32_t)(random() % 4000);
    m->rxbuf = 65536;
    m->skb_total = 98304; m->skb_free = 2048u * (uint32_t)(36 + random() % 12);
    return 0;
}
int wc_plat_temp(int *c) { *c = 41 + (int)(random() % 3); return 0; }
static int s_scanned;
int wc_plat_scan_start(void) { if (s_radio.role != WC_ROLE_STA) return -1; s_scanned = 1; return 0; }
int wc_plat_scan_list(struct wc_bss *out, int max)
{
    static const char *names[] = {"CCPB-HaLow", "voisin-ah", "hgic_ah_test"};
    int worst = getenv("WC_SCAN_WORST") != NULL;
    int n = s_scanned ? (worst ? max : 3) : 0;
    for (int i = 0; i < n && i < max; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        if (worst) memset(out[i].ssid, 0x01, 32);
        else strcpy(out[i].ssid, names[i % 3]);
        uint8_t b[6] = {0x4a, 0x06, 0x59, 0x99, 0x7d, (uint8_t)(0x88 + i)};
        memcpy(out[i].bssid, b, 6);
        out[i].signal = (int8_t)(-58 - 9 * i);
        out[i].encrypt = i != 1;
        out[i].bss_bw = 2;
        out[i].freq = (uint16_t)(8650 + 10 * i);
        strcpy(out[i].country, "EU");
    }
    return n < max ? n : max;
}
int wc_plat_noise(struct wc_noise *out, int max)
{
    int n = 0;
    for (int f = 8640; f <= 8670 && n < max; f += 10, n++) {
        out[n].freq = (uint16_t)f;
        out[n].min = (int8_t)(-100 + (f % 30) / 10);
        out[n].avg = (int8_t)(-95 + (f == 8650 ? 12 : 0));
        out[n].max = (int8_t)(-88 + (f == 8650 ? 20 : 0));
    }
    return n;
}
int wc_plat_acs_start(void) { wc_plat_log("ACS start\n"); return 0; }
void wc_plat_reboot(void) { g_reboots++; wc_plat_log("REBOOT requested (#%d)\n", g_reboots); }
void wc_plat_factory_reset(void) { unlink(s_store_path); wc_plat_log("FACTORY RESET\n"); }

/* ---------------------------------------------------------------------------- */
static int tap_open(const char *name, const char *host_ip)
{
    int fd = open("/dev/net/tun", O_RDWR);
    if (fd < 0) { perror("tun"); exit(1); }
    struct ifreq r;
    memset(&r, 0, sizeof(r));
    r.ifr_flags = IFF_TAP | IFF_NO_PI;
    strncpy(r.ifr_name, name, IFNAMSIZ - 1);
    if (ioctl(fd, TUNSETIFF, &r) < 0) { perror("TUNSETIFF"); exit(1); }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct ifreq q;
    memset(&q, 0, sizeof(q));
    strncpy(q.ifr_name, name, IFNAMSIZ - 1);
    struct sockaddr_in *a = (struct sockaddr_in *)&q.ifr_addr;
    a->sin_family = AF_INET;
    inet_pton(AF_INET, host_ip, &a->sin_addr);
    ioctl(s, SIOCSIFADDR, &q);
    inet_pton(AF_INET, "255.255.255.0", &a->sin_addr);
    ioctl(s, SIOCSIFNETMASK, &q);
    ioctl(s, SIOCGIFFLAGS, &q);
    q.ifr_flags |= IFF_UP | IFF_RUNNING;
    ioctl(s, SIOCSIFFLAGS, &q);
    close(s);
    return fd;
}

static void *tap_reader(void *arg)
{
    (void)arg;
    uint8_t buf[2048];
    for (;;) {
        ssize_t n = read(s_tap, buf, sizeof(buf));
        /* simulated bridge: frames not for the web stack go over the air */
        if (n > 0 && !webcfg_frame_from_wire(buf, (uint32_t)n) && s_air >= 0)
            sendto(s_air, buf, (size_t)n, 0, (struct sockaddr *)&s_peer, sizeof(s_peer));
    }
    return NULL;
}

static void *air_reader(void *arg)
{
    (void)arg;
    uint8_t buf[2048];
    for (;;) {
        ssize_t n = recv(s_air, buf, sizeof(buf), 0);
        if (link_down()) continue;
        /* simulated bridge: frames from the air go to the cable */
        if (n > 0 && !webcfg_frame_from_air(buf, (uint32_t)n) && s_tap >= 0)
            if (write(s_tap, buf, (size_t)n) < 0) { /* ignore */ }
    }
    return NULL;
}

static void radio_defaults(void)
{
    memset(&s_radio, 0, sizeof(s_radio));
    s_radio.role = WC_ROLE_AP;
    strcpy(s_radio.ssid, "hgic_ah_test");
    s_radio.encrypt = 1;
    for (int i = 0; i < 32; i++) s_radio.key[i] = (uint8_t)i;
    s_radio.chan_list[0] = 8660;
    s_radio.chan_cnt = 1;
    s_radio.bss_bw = 2;
    s_radio.tx_power = 14;
    s_radio.tx_mcs = 255;
    s_radio.beacon_int = 500;
    s_radio.dtim_period = 2;
    s_radio.heartbeat_int = 500;
    s_radio.ack_tmo = 0;
    s_radio.agg_cnt = 0;
    s_radio.bss_max_idle = 300;
    s_radio.max_sta = 8;
    strcpy(s_radio.country, "EU");
    s_radio.mcast_mcs = 255;
    s_radio.mcast_to_ucast = 1;
    s_radio.paired_cnt = 2;
    for (int i = 0; i < 2; i++) {
        uint8_t mac[6] = {0x00, 0x1c, 0xc2, 0xaa, 0xbb, (uint8_t)(0x10 + i)};
        memcpy(s_radio.paired[i], mac, 6);
    }
}

int main(int argc, char **argv)
{
    if (argc > 1) s_store_path = argv[1];
    srandom((unsigned)time(NULL));
    radio_defaults();
    if (getenv("WC_MACLAST")) s_mac_last = (uint8_t)strtol(getenv("WC_MACLAST"), NULL, 16);
    if (!getenv("WC_NOTAP")) s_tap = tap_open("tapw0", "10.99.0.1");
    if (getenv("WC_AIR_LOCAL") && getenv("WC_AIR_PEER")) {
        struct sockaddr_in me;
        s_air = socket(AF_INET, SOCK_DGRAM, 0);
        memset(&me, 0, sizeof(me));
        me.sin_family = AF_INET;
        me.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        me.sin_port = htons((uint16_t)atoi(getenv("WC_AIR_LOCAL")));
        bind(s_air, (struct sockaddr *)&me, sizeof(me));
        s_peer = me;
        s_peer.sin_port = htons((uint16_t)atoi(getenv("WC_AIR_PEER")));
    }
    webcfg_early_init();
    if (getenv("WC_STATIC")) {
        g_wc_store.ip_mode = WC_IP_STATIC;
        wc_ip_parse(getenv("WC_STATIC"), g_wc_store.ip);
        g_wc_store.mask[0] = 255; g_wc_store.mask[1] = 255; g_wc_store.mask[2] = 255; g_wc_store.mask[3] = 0;
    }
    if (getenv("WC_FB")) wc_ip_parse(getenv("WC_FB"), g_wc_store.fb_ip);
    if (!webcfg_boot_guard()) { printf("SAFE MODE (exit)\n"); return 3; }
    wc_core_init();
    pthread_t th;
    if (s_tap >= 0) pthread_create(&th, NULL, tap_reader, NULL);
    if (s_air >= 0) pthread_create(&th, NULL, air_reader, NULL);
    wc_core_task(NULL);
    return 0;
}

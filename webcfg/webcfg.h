/*
 * webcfg.h - embedded web configurator for Taixin TXW8301 HaLow bridges.
 *
 * Public entry points used by the (patched) SDK files:
 *   main.c     : webcfg_early_init(), webcfg_role_locked(), webcfg_start()
 *   gmac_bus.c : webcfg_frame_from_wire(), webcfg_frame_from_air()
 *   device.c   : webcfg_store_export()   (called before every syscfg write)
 */
#ifndef WEBCFG_H
#define WEBCFG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WEBCFG_VERSION      "1.2.6"
#define WEBCFG_HTTP_PORT    80
#define WEBCFG_DISC_PORT    48555   /* node answers discovery requests here  */
#define WEBCFG_DISC_REPLY   48556   /* requests and replies are sent here    */

/* Call once the persistent config has been read from flash (after
 * syscfg_init / wnb_load_cfg), before the radio role is decided. */
void webcfg_early_init(void);

/* 1 when the radio role must come from the saved config instead of the
 * hardware role pin / switch. */
int  webcfg_role_locked(void);

/* Start the web stack task (after wnb_init). */
void webcfg_start(void);

/* Boot guard: returns 0 when the web stack must NOT be started this time
 * (it failed to stay up 30 s on the last WEBCFG_SAFE_TRIES boots), so the
 * bridge and the Ethernet OTA updater always remain reachable. */
#define WEBCFG_SAFE_TRIES   3
#define WEBCFG_STABLE_MS    30000u
int  webcfg_boot_guard(void);

/* Holding the pair button this long erases all settings (main.c, pair key task) */
#define WEBCFG_RESET_HOLD_MS       15000   /* button also starts pairing   */
#define WEBCFG_RESET_HOLD_SHORT_MS 10000   /* button only resets            */
#define WEBCFG_KEY_PAIR_RESET 0            /* stock pairing + long-press reset */
#define WEBCFG_KEY_RESET      1            /* long-press reset only           */
#define WEBCFG_KEY_OFF        2            /* button ignored                  */
int  webcfg_pair_key_mode(void);
void webcfg_factory_reset_now(void);       /* any task context, does not return */

/* Frame interception, called by the Ethernet bus driver.
 * Return 1 when the frame was addressed to the web configurator and must NOT
 * be forwarded any further, 0 otherwise (a copy may have been kept, e.g. for
 * broadcast ARP / DHCP). Safe to call from interrupt context, never blocks. */
int  webcfg_frame_from_wire(const uint8_t *frame, uint32_t len);
int  webcfg_frame_from_air(const uint8_t *frame, uint32_t len);

/* Persistence helper: copies the 128-byte web settings block to `dst`
 * (called right before the system config is written to flash). */
void webcfg_store_export(uint8_t *dst, uint32_t size);
/* ... and reads it back after the system config has been loaded. */
void webcfg_store_import(const uint8_t *src, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif /* WEBCFG_H */

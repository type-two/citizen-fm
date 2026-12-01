/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the fm1-base template this began as) and monster (the citizen) */
/* FM-3000 CITIZEN: a synth and a modulation source made from a design file (citizen.h has the engine and the words;
 * PROTOCOL.md how the artwork arrives). This header is the app's half of the contract with the platform
 * (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "CITIZEN"
#define APP_SPLASH_RGB RGB(240, 240, 235)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */
#define APP_CANVAS_PX (240u * 80u)       /* the biggest piece of screen drawn at once: the picture */
#define APP_SYSEX                        /* the artwork, from tools/citizen.py (PROTOCOL.md) */
int app_sysex(const uint8_t *p, uint32_t n);
#define APP_USB_HOST_NAME                /* ALONE: the name of the machine on the USB port */

/* the store: the settings, the panel calibration (the platform's) and Bluetooth's record, and their flash offsets.
 * The artwork is not a store object: it lives in the data area from PLAT_DATA_LO (app.c "kept") */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the engine, the saved settings, the artwork kept in flash */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
void app_ui_init(void);                  /* the first screen, after the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input, and the curves' controllers out */
void app_say(const char *a, const char *b);   /* a short message on the screen and to a screen reader */

/* the host simulator's checks (host/plat_host.c):
 *   expect WHAT N       app.c app_expect lists them
 *   text WHAT TEXT...   what the screen says: msg1, msg2, page, art
 *   frames FILE [FIRST [COUNT]]   lines of FILE (SysEx frames in hex, as tools/citizen.py writes them) to app_sysex */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_CMD
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d);
#define APP_HOST_FAILS
int app_host_fails(void);
#define APP_HOST_REBOOT                  /* a reboot forgets what RAM held: the artwork, unless SAVE kept it */
void app_host_reboot(void);

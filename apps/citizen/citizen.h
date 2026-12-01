/* SPDX-License-Identifier: MPL-2.0 */
/* CITIZEN's engine (citizen.c, its own -O2 unit): a wavetable synth whose waves, modulation curves, scale and colours
 * come from a piece of artwork (tools/citizen.py makes one from a Photoshop file).
 *
 * Words: the ARTWORK is everything a design file became (cz_art_t). Its TABLE is 64 single-cycle waves, one for each
 * band of the picture from top to bottom; SCAN is which of them plays. Its four CURVES are lines drawn in the file,
 * played in time as slow shapes: inside (to the scan, the filter, the pitch, the level) and out as MIDI controllers.
 * Its SCALE is the pitch classes its colours stand for.
 *
 * Who runs what: cz_render (and everything it calls) runs in the audio interrupt. The cz_* calls below it run in the
 * main loop; they talk to the interrupt through a small queue (notes) and single flags. */
#pragma once
#include <stdint.h>

#define CZ_ROWS 64u
#define CZ_WLEN 256u
#define CZ_IMG_W 240u
#define CZ_IMG_H 80u
#define CZ_NCURVE 4u
#define CZ_CLEN 256u
#define CZ_NCOL 8u
#define CZ_NVOICE 8u

#define CZ_ART_MAGIC 0x315A5443u         /* "CTZ1" */
typedef struct {
    uint32_t magic;
    uint16_t scale;                      /* bit n: pitch class n (0 = C) is one of the artwork's */
    uint8_t root;                        /* 0 .. 11 */
    uint8_t ncol;                        /* colours in pal, 0 .. 8 (0: the screen keeps its own) */
    uint8_t img_y0, img_h;               /* the rows of img the artwork fills: the scan line travels these */
    uint8_t ncurve, rsv;                 /* curves the file really had, 0 .. 4 (the rest are stand-ins) */
    uint16_t pal[CZ_NCOL];               /* RGB565, strongest first */
    char name[24];                       /* 0-ended */
    uint8_t curve[CZ_NCURVE][CZ_CLEN];   /* 0 .. 127 */
    int16_t tab[CZ_ROWS][CZ_WLEN];
    uint8_t img[CZ_IMG_H * CZ_IMG_W * 2u];   /* RGB565 as the screen takes it: the high byte first */
} cz_art_t;
#define CZ_ART_BYTES 72244u
_Static_assert(sizeof(cz_art_t) == CZ_ART_BYTES, "the artwork's layout is tools/citizen.py's too");
extern cz_art_t cz_art;

enum { CZ_TO_OFF, CZ_TO_SCAN, CZ_TO_CUTOFF, CZ_TO_PITCH, CZ_TO_LEVEL, CZ_TO_NOTES, CZ_NTO };
/* what a curve is sent out as: a controller, a 14-bit parameter number (NRPN), pitch bend, channel pressure, or notes */
enum { CZ_OUT_OFF, CZ_OUT_CC, CZ_OUT_NRPN, CZ_OUT_BEND, CZ_OUT_PRESS, CZ_OUT_NOTES, CZ_NOUT };
enum { CZ_KEYS_SELF, CZ_KEYS_OUT, CZ_KEYS_BOTH, CZ_NKEYS };
enum { CZ_LINK_MAC, CZ_LINK_ALONE };
#define CZ_NLEN 6u                       /* a curve's length: 1, 2, 4, 8, 16 or 32 beats */

/* everything that is kept (the store's settings object holds this whole) */
#define CZ_MAGIC 0x435A5332u             /* "CZS2" */
typedef struct {
    uint32_t magic;
    int8_t octave;                       /* -2 .. +2 */
    uint8_t page, link, lock, retrig, hold, keys, chan;   /* chan 0 .. 15 */
    uint16_t scan;                       /* 0 .. 1000: top of the picture to its foot */
    uint16_t bpm;                        /* 40 .. 240 */
    uint8_t detune, cutoff, reso, level, attack, release;   /* 0 .. 100 */
    uint8_t plain;                       /* 0: ATTITUDE, the knobs under their other names (app.c); 1: plain names */
    uint8_t rsv;
    struct {
        uint8_t to, out;                 /* to: CZ_TO_* (inside); out: CZ_OUT_* */
        uint8_t msb, lsb;                /* out CC: msb is its number; NRPN: the parameter's two halves */
        uint16_t max;                    /* NRPN: the parameter's highest value (above 127: sent in 14 bits) */
        uint8_t depth, len;              /* depth 0 .. 100; len: index of 1 .. 32 beats */
        char label[14];                  /* the parameter's name on the other machine, from a device list; "" none */
    } cv[CZ_NCURVE];
} cz_set_t;
extern cz_set_t cz_set;

/* what the screen and the controllers read (written by the interrupt) */
typedef struct {
    volatile uint8_t voices, running, ext;   /* ext: following MIDI clock */
    volatile uint16_t ext_bpm;
    volatile float out_level;
    volatile float scan;                 /* where the scan is now, curves and pressure and all: 0 .. 1 */
    volatile uint8_t live;               /* a live picture is playing (cz_live_wave), not the artwork's table */
    volatile float cph[CZ_NCURVE];       /* each curve's place, 0 .. 1 */
    volatile float cval[CZ_NCURVE];      /* and its height there, 0 .. 1 */
} cz_state_t;
extern cz_state_t cz_st;

void cz_init(void);
void cz_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void cz_panic(void);

/* main loop */
void cz_note(int32_t note, uint32_t vel);          /* vel 0: off. From the keys (the interrupt reads MIDI itself) */
void cz_release_all(void);
void cz_mod(uint32_t v);                           /* the keys' pressure, 0 .. 127: it pushes the scan on */
void cz_run(int on);                               /* the curves go, or stop where they are */
void cz_builtin(void);                             /* the firmware's own artwork into cz_art */
int cz_art_ok(const cz_art_t *a);                  /* what came from outside can be played and drawn */
uint32_t cz_beats(uint32_t len);
/* NOTES: the note a curve's height stands for. depth 100 is three octaves up from the C below middle C (moved by the
 * octave), and the note is the nearest of the artwork's scale at or below that height */
int32_t cz_curve_note(float height, uint32_t depth);                   /* a curve's length in beats */
/* LIVE: a wave at a time from a moving picture (tools/citizen.py live). Each new wave is reached from the last one
 * over the time between them, so 15 a second sounds like one thing moving. With it come the four curves' heights,
 * which take the place of the drawn curves while it lasts. cz_live_stop goes back to the artwork the same way. */
void cz_live_wave(const int16_t *w, const uint8_t *heights);   /* 256 samples; four heights, 0 .. 127 */
void cz_live_stop(void);
void cz_live_values(const uint8_t *heights, int on);   /* the four heights alone, no wave (a pen): on 0 ends it */
extern int16_t cz_live[2][CZ_WLEN];      /* the wave it comes from and the wave it goes to (the screen draws [1]) */
void cz_hold(int on);                              /* 1: the interrupt leaves the artwork alone and is silent */
uint32_t cz_sum(const uint8_t *p, uint32_t n);     /* a checksum for what is kept in flash and what is sent */

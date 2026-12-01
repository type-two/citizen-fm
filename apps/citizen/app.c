/* SPDX-License-Identifier: MPL-2.0 */
/* CITIZEN: the panel, the screen, how the artwork arrives and what is kept (citizen.c is the engine; citizen.h has the
 * words; PROTOCOL.md the SysEx). Part of the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c
 * and announce.c are in scope.
 *
 * The panel:
 *   PLAY the curves go / stop     FX link: MAC (a computer on the USB port) / ALONE (a MIDI machine on it)
 *   SEL scale lock: the keys keep to the artwork's colours     ARP retrig: a new phrase starts the curves again
 *   GLO hold: keys stay down     ENV keys to: SELF / OUT / BOTH     EDIT the next page of knobs
 *   SAVE keep the artwork and the settings     HOME hold: the built-in artwork again     OCT- OCT+ octave
 *   SEQ attitude: the knobs under their other names (OPINION, DISDAIN, GATEKEEP ...) or their plain ones
 *   SELECT page   ALGO tempo   PRESET scan   K1 .. K4 the page's four:
 *     SOUND    detune, cutoff, resonance, level       PLAY  attack, release, MIDI channel, keys to
 *     CURVE n  to (inside), out (a controller, a named parameter of the device list, bend, pressure, notes), depth,
 *              length */
#include "fastmath.h"
#include "citizen.h"

static uint8_t set_dirty;                /* something changed since the last SAVE: SAVE is lit */
static uint8_t art_builtin = 1;          /* cz_art is the firmware's own */

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12) { cz_render(lr, n, master_q12); }
void app_panic(void) { cz_panic(); }

#define NPAGE (2u + CZ_NCURVE)
static const char *const PAGE_NAME[NPAGE] = {"SOUND", "PLAY", "CURVE 1", "CURVE 2", "CURVE 3", "CURVE 4"};
static const char *const TO_NAME[CZ_NTO] = {"OFF", "SCAN", "CUTOFF", "PITCH", "LEVEL", "NOTES"};
static const char *const KEYS_NAME[CZ_NKEYS] = {"SELF", "OUT", "BOTH"};
static const char *const LEN_NAME[CZ_NLEN] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS", "4 BARS", "8 BARS"};
static const char *const LINK_NAME[2] = {"MAC", "ALONE"};
static const char *const PAR_NAME[2][4] = {{"DETUNE", "CUTOFF", "RESONANCE", "LEVEL"},
                                           {"ATTACK", "RELEASE", "CHANNEL", "KEYS TO"}};
static const char *const PAR_SHORT[3][4] = {{"DETUNE", "CUTOFF", "RESO", "LEVEL"},
                                            {"ATTACK", "RELEASE", "CHANNEL", "KEYS TO"},
                                            {"TO", "OUT", "DEPTH", "LENGTH"}};
static const char *const CV_NAME[4] = {"TO", "OUT", "DEPTH", "LENGTH"};

/* ATTITUDE: what some things are called while it is on (the default). Nothing but the words changes. The second
 * word is the short one, for a cell 60 pixels wide */
static const char *const ATT[][3] = {
    {"SCAN", "OPINION", "OPINION"},       {"TEMPO", "DEADLINE", "DEADLINE"},
    {"DETUNE", "DISDAIN", "DISDAIN"},     {"CUTOFF", "GATEKEEP", "GATEKEEP"},
    {"RESONANCE", "ECHOCHAMBER", "ECHOCHMBR"}, {"RESO", "ECHOCHAMBER", "ECHOCHMBR"},
    {"LEVEL", "SWAGGER", "SWAGGER"},      {"ATTACK", "HATE", "HATE"},
    {"RELEASE", "GRUDGE", "GRUDGE"},      {"TO", "JUDGE", "JUDGE"},
    {"DEPTH", "SNOB", "SNOB"},            {"SCALE LOCK", "TASTE", "TASTE"},
    {"SCALE", "TASTE", "TASTE"},          {"HOLD", "DWELL ON IT", "DWELL"},
};

static int same(const char *a, const char *b)   /* (the chip's library has no strcmp) */
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static const char *nm2(const char *plain, int brief)
{
    uint32_t i;
    if (!cz_set.plain)
        for (i = 0; i < sizeof ATT / sizeof ATT[0]; i++)
            if (same(plain, ATT[i][0]))
                return ATT[i][brief ? 2 : 1];
    return plain;
}
static const char *nm(const char *plain) { return nm2(plain, 0); }      /* as a message says it */
static const char *nms(const char *plain) { return nm2(plain, 1); }     /* as a cell or a chip says it */

static void settings_defaults(void)
{
    memset(&cz_set, 0, sizeof cz_set);
    cz_set.magic = CZ_MAGIC;
    cz_set.scan = 250;
    cz_set.bpm = 120;
    cz_set.detune = 30;
    cz_set.cutoff = 100;
    cz_set.reso = 20;
    cz_set.level = 70;
    cz_set.attack = 20;
    cz_set.release = 60;
    cz_set.cv[0].to = CZ_TO_SCAN;            /* the first line drawn moves the scan: the picture plays itself */
    cz_set.cv[0].depth = 60;
    cz_set.cv[0].len = 4;
    cz_set.cv[1].out = CZ_OUT_CC;            /* the second goes out, to a filter on most machines */
    cz_set.cv[1].msb = 74;
    cz_set.cv[1].depth = 100;
    cz_set.cv[1].len = 2;
    cz_set.cv[2].depth = cz_set.cv[3].depth = 100;
    cz_set.cv[2].len = cz_set.cv[3].len = 2;
}

static int settings_ok(void)
{
    uint32_t k;
    if (cz_set.magic != CZ_MAGIC || cz_set.octave < -2 || cz_set.octave > 2 || cz_set.page >= NPAGE ||
        cz_set.link > 1u || cz_set.lock > 1u || cz_set.retrig > 1u || cz_set.hold > 1u || cz_set.keys >= CZ_NKEYS ||
        cz_set.chan > 15u || cz_set.plain > 1u || cz_set.scan > 1000u || cz_set.bpm < 40u || cz_set.bpm > 240u || cz_set.detune > 100u ||
        cz_set.cutoff > 100u || cz_set.reso > 100u || cz_set.level > 100u || cz_set.attack > 100u ||
        cz_set.release > 100u)
        return 0;
    for (k = 0; k < CZ_NCURVE; k++)
        if (cz_set.cv[k].to >= CZ_NTO || cz_set.cv[k].out >= CZ_NOUT || cz_set.cv[k].msb > 127u ||
            cz_set.cv[k].lsb > 127u || cz_set.cv[k].max > 16383u || cz_set.cv[k].depth > 100u ||
            cz_set.cv[k].len >= CZ_NLEN || cz_set.cv[k].label[sizeof cz_set.cv[k].label - 1u])
            return 0;
    return 1;
}

/* ------------------------------------------------------------------- kept --- */
/* SAVE keeps everything: the settings in the store, the artwork in the flash's data area. One sector says what is
 * kept (keep_t), the sectors after it are cz_art as it is in RAM. The head sector is erased first and written last, so
 * a SAVE cut short leaves the built-in artwork, never a wrong one. A head with builtin 1: no artwork is kept. */
#define SECTOR 4096u
#define KEEP_HEAD PLAT_DATA_LO
#define KEEP_DATA (PLAT_DATA_LO + SECTOR)
#define KEEP_MAGIC 0x4B454550u           /* "KEEP" */
typedef struct {
    uint32_t magic, builtin, sum;
    uint32_t hsum;                       /* of everything before it */
} keep_t;

static struct {
    uint8_t on, failed;
    uint32_t i, n;                       /* the sector in hand, of how many */
} ck;

/* The device list: the parameters of one machine by name, from the Mac (tools/citizen.py device; PROTOCOL.md 08).
 * A curve's OUT steps through them. A curve keeps its own copy of the one it chose, so a new list changes no curve.
 * Kept by SAVE in the sector after the artwork's. */
#define DEV_MAX 96u
#define DEV_PART 28u                     /* entries a frame carries */
#define DEV_MAGIC 0x31564544u            /* "DEV1" */
#define KEEP_DEV (KEEP_DATA + 18u * SECTOR)
typedef struct {
    uint8_t kind, msb, lsb, max_hi, max_lo;   /* kind: CZ_OUT_CC or CZ_OUT_NRPN; max in 14 bits */
    char name[13];
} dev_ent_t;
typedef struct {
    uint32_t magic;
    char name[24];
    uint8_t n, rsv[3];
    dev_ent_t e[DEV_MAX];
    uint32_t sum;                        /* of everything before it */
} devlist_t;
static devlist_t dev;

static int dev_ok(const devlist_t *d)
{
    uint32_t i;
    if (d->magic != DEV_MAGIC || d->n > DEV_MAX || d->name[sizeof d->name - 1u] ||
        d->sum != cz_sum((const uint8_t *)d, sizeof *d - 4u))
        return 0;
    for (i = 0; i < d->n; i++)
        if ((d->e[i].kind != CZ_OUT_CC && d->e[i].kind != CZ_OUT_NRPN) || d->e[i].msb > 127u || d->e[i].lsb > 127u ||
            d->e[i].max_hi > 127u || d->e[i].max_lo > 127u || d->e[i].name[sizeof d->e[i].name - 1u])
            return 0;
    return 1;
}

static void dev_none(void)
{
    memset(&dev, 0, sizeof dev);
    dev.magic = DEV_MAGIC;
    dev.sum = cz_sum((const uint8_t *)&dev, sizeof dev - 4u);
}

static void kept_load(void)
{
    const keep_t *k = (const keep_t *)(const void *)plat_data(KEEP_HEAD);
    const uint8_t *d = plat_data(KEEP_DATA);
    if (plat_store_load(OBJ_SETTINGS, &cz_set, sizeof cz_set) != (int)sizeof cz_set || !settings_ok())
        settings_defaults();
    cz_set.hold = 0;                         /* (nothing is held down at power on) */
    if (plat_data(KEEP_DEV) && dev_ok((const devlist_t *)(const void *)plat_data(KEEP_DEV)))
        memcpy(&dev, plat_data(KEEP_DEV), sizeof dev);
    else
        dev_none();
    art_builtin = 1;
    if (k && d && k->magic == KEEP_MAGIC && !k->builtin && k->hsum == cz_sum((const uint8_t *)k, sizeof *k - 4u) &&
        k->sum == cz_sum(d, CZ_ART_BYTES) && cz_art_ok((const cz_art_t *)(const void *)d)) {
        memcpy(&cz_art, d, CZ_ART_BYTES);
        art_builtin = 0;
    } else {
        cz_builtin();
    }
}

void app_init(void)
{
    cz_hold(1);
    cz_init();
    kept_load();
    cz_hold(0);
    plat_usb_audio_full(1);                  /* what a computer records is at full level, whatever MASTER says */
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];                     /* a short message over the header */
    uint32_t msg_until;
    uint32_t keys, btn;                  /* held at the last input */
    uint32_t home_t;                     /* when HOME went down (0: not held, or its hold already acted) */
    uint8_t d_head, d_pic, d_strip, d_par, d_foot;   /* what needs drawing again */
    uint8_t knote[NKEYS];                /* the note each held key plays (the scale lock may have moved it) */
    uint8_t mod, link_now, boot_link;    /* link_now: what the USB port is at this moment */
    uint16_t out_last[CZ_NCURVE];        /* the value last sent for each curve (0xFFFF: none yet) */
    uint8_t onote[CZ_NCURVE];            /* the note each curve holds on the other machine (0: none) */
    uint16_t pal_amb, pal_hi;            /* the screen's own colours, for when the artwork has none */
    uint32_t anim_t, cc_out;             /* cc_out: controllers sent since boot */
    uint32_t cpu_t, cpu_was;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)     /* signed, no padding */
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.d_head = 1;
    if (ann_on()) {                          /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void all_dirty(void) { ui.d_head = ui.d_pic = ui.d_strip = ui.d_par = ui.d_foot = 1; }

static void changed(void)                    /* a setting changed */
{
    set_dirty = 1;
    ui.d_pic = ui.d_strip = ui.d_par = ui.d_foot = 1;
}

/* the artwork's two strongest colours become the screen's (values and highlights); without any, the screen's own */
static void theme(void)
{
    pal[4] = cz_art.ncol ? cz_art.pal[0] : ui.pal_hi;
    pal[3] = cz_art.ncol > 1u ? cz_art.pal[1] : cz_art.ncol ? cz_art.pal[0] : ui.pal_amb;
}

/* what a curve goes out as, in the few letters a cell holds: "CC 74", "N1.101", "BEND" */
static void out_code(uint32_t k, char *t)
{
    char n[8];
    t[0] = 0;
    switch (cz_set.cv[k].out) {
    case CZ_OUT_CC:
        text_cat(t, "CC ");
        int_text(cz_set.cv[k].msb, n);
        text_cat(t, n);
        break;
    case CZ_OUT_NRPN:
        text_cat(t, "N");
        int_text(cz_set.cv[k].msb, n);
        text_cat(t, n);
        text_cat(t, ".");
        int_text(cz_set.cv[k].lsb, n);
        text_cat(t, n);
        break;
    case CZ_OUT_BEND:
        text_cat(t, "BEND");
        break;
    case CZ_OUT_PRESS:
        text_cat(t, "PRESS");
        break;
    case CZ_OUT_NOTES:
        text_cat(t, "NOTES");
        break;
    default:
        text_cat(t, "OFF");
        break;
    }
}

/* OUT steps through one list: OFF, the device list's parameters, controllers 1 .. 127, bend, pressure, notes */
static uint32_t out_sel(uint32_t k)          /* where in that list a curve's OUT is */
{
    uint32_t i;
    switch (cz_set.cv[k].out) {
    case CZ_OUT_CC:
    case CZ_OUT_NRPN:
        for (i = 0; i < dev.n; i++)
            if (cz_set.cv[k].label[0] && dev.e[i].kind == cz_set.cv[k].out && dev.e[i].msb == cz_set.cv[k].msb &&
                (dev.e[i].kind == CZ_OUT_CC || dev.e[i].lsb == cz_set.cv[k].lsb))
                return 1u + i;
        return cz_set.cv[k].out == CZ_OUT_CC && cz_set.cv[k].msb ? dev.n + cz_set.cv[k].msb : 0u;
    case CZ_OUT_BEND:
        return dev.n + 128u;
    case CZ_OUT_PRESS:
        return dev.n + 129u;
    case CZ_OUT_NOTES:
        return dev.n + 130u;
    default:
        return 0;
    }
}

static void out_pick(uint32_t k, uint32_t sel)
{
    memset(cz_set.cv[k].label, 0, sizeof cz_set.cv[k].label);
    cz_set.cv[k].msb = cz_set.cv[k].lsb = 0;
    cz_set.cv[k].max = 0;
    if (!sel) {
        cz_set.cv[k].out = CZ_OUT_OFF;
    } else if (sel <= dev.n) {
        const dev_ent_t *e = &dev.e[sel - 1u];
        cz_set.cv[k].out = e->kind;
        cz_set.cv[k].msb = e->msb;
        cz_set.cv[k].lsb = e->lsb;
        cz_set.cv[k].max = (uint16_t)((uint32_t)e->max_hi << 7 | e->max_lo);
        memcpy(cz_set.cv[k].label, e->name, sizeof e->name);
    } else if (sel <= dev.n + 127u) {
        cz_set.cv[k].out = CZ_OUT_CC;
        cz_set.cv[k].msb = (uint8_t)(sel - dev.n);
    } else {
        cz_set.cv[k].out = (uint8_t)(sel == dev.n + 128u ? CZ_OUT_BEND : sel == dev.n + 129u ? CZ_OUT_PRESS : CZ_OUT_NOTES);
    }
}

static void par_text(uint32_t page, uint32_t i, char *t)
{
    t[0] = 0;
    if (page == 0u) {
        int_text(i == 0u ? cz_set.detune : i == 1u ? cz_set.cutoff : i == 2u ? cz_set.reso : cz_set.level, t);
    } else if (page == 1u) {
        if (i == 0u)
            int_text(cz_set.attack, t);
        else if (i == 1u)
            int_text(cz_set.release, t);
        else if (i == 2u)
            int_text(cz_set.chan + 1, t);
        else
            text_cat(t, KEYS_NAME[cz_set.keys]);
    } else {
        uint32_t k = page - 2u;
        if (i == 0u)
            text_cat(t, nm(TO_NAME[cz_set.cv[k].to]));
        else if (i == 1u)
            out_code(k, t);
        else if (i == 2u)
            int_text(cz_set.cv[k].depth, t);
        else
            text_cat(t, LEN_NAME[cz_set.cv[k].len]);
    }
}

static void scan_text(char *t)               /* "25.0 %" */
{
    char s[4];
    int_text(cz_set.scan / 10, t);
    text_cat(t, ".");
    int_text(cz_set.scan % 10, s);
    text_cat(t, s);
    text_cat(t, " %");
}

static void par_turn(uint32_t page, uint32_t i, int32_t e)
{
    char t[16];
    if (page == 0u) {
        uint8_t *p = i == 0u ? &cz_set.detune : i == 1u ? &cz_set.cutoff : i == 2u ? &cz_set.reso : &cz_set.level;
        *p = (uint8_t)clamp((int32_t)*p + e * 2, 0, 100);
    } else if (page == 1u) {
        if (i == 0u)
            cz_set.attack = (uint8_t)clamp((int32_t)cz_set.attack + e * 2, 0, 100);
        else if (i == 1u)
            cz_set.release = (uint8_t)clamp((int32_t)cz_set.release + e * 2, 0, 100);
        else if (i == 2u)
            cz_set.chan = (uint8_t)clamp((int32_t)cz_set.chan + e, 0, 15);
        else
            cz_set.keys = (uint8_t)clamp((int32_t)cz_set.keys + e, 0, (int32_t)CZ_NKEYS - 1);
    } else {
        uint32_t k = page - 2u;
        if (i == 0u)
            cz_set.cv[k].to = (uint8_t)clamp((int32_t)cz_set.cv[k].to + e, 0, (int32_t)CZ_NTO - 1);
        else if (i == 1u)
            out_pick(k, (uint32_t)clamp((int32_t)out_sel(k) + e, 0, (int32_t)dev.n + 130));
        else if (i == 2u)
            cz_set.cv[k].depth = (uint8_t)clamp((int32_t)cz_set.cv[k].depth + e * 2, 0, 100);
        else
            cz_set.cv[k].len = (uint8_t)clamp((int32_t)cz_set.cv[k].len + e, 0, (int32_t)CZ_NLEN - 1);
        ui.out_last[k] = 0xFFFFu;
    }
    changed();
    par_text(page, i, t);
    if (page >= 2u && i == 1u && cz_set.cv[page - 2u].label[0])   /* a named parameter: its name, not its number */
        app_say("OUT", cz_set.cv[page - 2u].label);
    else
        app_say(nm(page < 2u ? PAR_NAME[page][i] : CV_NAME[i]), t);
}

/* a screen reader that has just started listening (or asks) hears the whole screen */
static void speak(void)
{
    char t[160], n[24];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". ARTWORK ");
        text_cat(t, cz_art.name);
        text_cat(t, ". PAGE ");
        text_cat(t, PAGE_NAME[cz_set.page]);
        text_cat(t, ". ");
        text_cat(t, nm("SCAN"));
        text_cat(t, " ");
        scan_text(n);
        text_cat(t, n);
        text_cat(t, ". LINK ");
        text_cat(t, LINK_NAME[ui.link_now]);
        text_cat(t, cz_st.running ? ". CURVES GOING" : ". CURVES STOPPED");
        if (cz_set.lock) {
            text_cat(t, ". ");
            text_cat(t, nm("SCALE LOCK"));
        }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

/* ----------------------------------------------------------- the artwork in --- */
/* PROTOCOL.md. Frames (the bytes between F0 and F7): 7D 43 5A cmd ...
 *   01 len(3)            begin: len must be CZ_ART_BYTES
 *   02 index(2) packed   a piece: 448 bytes of the artwork (the last one fewer), 7 bytes as 8 (their top bits first)
 *   03 sum(5)            end: cz_sum of the whole; then it is checked and becomes the artwork
 *   04                   who is there
 *   05 packed            LIVE: a wave (256 samples) and four heights; answered with the scan, 0 .. 1000
 *   06 packed            LIVE: a line for the picture, 120 pixels; not answered
 *   08 part total packed  the device list: its name and up to 28 parameters a frame (part 0 first); answered
 *   07 h1 h2 h3 h4       PEN: four heights, 0 .. 127, in place of the curves' own; answered with the scan
 * Every frame is answered: 7D 43 5A 7F cmd status value(2): status 0 done; value the next piece wanted. */
#define SX_PIECE 448u
enum { SX_OK, SX_SIZE, SX_ORDER, SX_SUM, SX_NOT_ART, SX_BUSY };
static uint8_t stage[CZ_ART_BYTES] PLAT_POOL;
static struct {
    uint8_t on, last_status;
    uint32_t got, next, t, frames;
} rx;

/* LIVE: waves from a moving picture, a line of it at a time down the screen */
static uint8_t live_img[CZ_IMG_H * CZ_IMG_W * 2u] PLAT_POOL;
static struct {
    uint8_t on, pen;                     /* pen: heights alone are coming (cmd 07), the artwork still the sound */
    uint32_t t, waves, lines;            /* when the last wave came; how many, since boot */
    uint32_t pen_t, pens;
} lv;

/* a frame's packed body: each group is the top bits, then up to 7 bytes without them. The bytes it held */
static uint32_t sx_unpack(const uint8_t *p, uint32_t n, uint8_t *d, uint32_t max)
{
    uint32_t i, j, got = 0;
    for (i = 0; i < n; i += 8u)
        for (j = 1; j < 8u && i + j < n; j++)
            if (got < max)
                d[got++] = (uint8_t)(p[i + j] | (p[i] >> (j - 1u) & 1u) << 7);
    return got;
}

static void sx_answer(uint32_t cmd, uint32_t status, uint32_t v)
{
    uint8_t f[10] = {0xF0, 0x7D, 0x43, 0x5A, 0x7F, (uint8_t)cmd, (uint8_t)status, (uint8_t)(v >> 7 & 0x7Fu),
                     (uint8_t)(v & 0x7Fu), 0xF7};
    rx.last_status = (uint8_t)status;
    (void)plat_sysex_send(f, sizeof f);
}

static void art_take(void)                   /* the staged artwork becomes the one that plays */
{
    cz_hold(1);
    memcpy(&cz_art, stage, CZ_ART_BYTES);
    cz_hold(0);
    art_builtin = 0;
    theme();
    set_dirty = 1;
    all_dirty();
    app_say("ARTWORK", cz_art.name);
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t i, v;
    if (n < 4u || p[0] != 0x7Du || p[1] != 0x43u || p[2] != 0x5Au)
        return 0;
    rx.frames++;
    switch (p[3]) {
    case 0x01:
        v = n >= 7u ? (uint32_t)p[4] << 14 | (uint32_t)p[5] << 7 | p[6] : 0u;
        if (ck.on) {
            sx_answer(1, SX_BUSY, 0);
        } else if (v != CZ_ART_BYTES) {
            sx_answer(1, SX_SIZE, 0);
        } else {
            rx.on = 1;
            rx.got = rx.next = 0;
            rx.t = plat_ms();
            ui.d_head = 1;
            sx_answer(1, SX_OK, 0);
        }
        break;
    case 0x02:
        v = n >= 6u ? (uint32_t)p[4] << 7 | p[5] : 0xFFFFu;
        if (!rx.on || v != rx.next) {
            sx_answer(2, SX_ORDER, rx.next);
            break;
        }
        rx.got += sx_unpack(p + 6, n - 6u, stage + rx.got, CZ_ART_BYTES - rx.got);
        rx.next++;
        rx.t = plat_ms();
        ui.d_head = 1;
        sx_answer(2, SX_OK, rx.next);
        break;
    case 0x03:
        v = n >= 9u ? (uint32_t)p[4] << 28 | (uint32_t)p[5] << 21 | (uint32_t)p[6] << 14 | (uint32_t)p[7] << 7 | p[8] : 0u;
        if (!rx.on || rx.got != CZ_ART_BYTES) {
            sx_answer(3, SX_ORDER, rx.next);
        } else if (n < 9u || v != cz_sum(stage, CZ_ART_BYTES)) {
            sx_answer(3, SX_SUM, 0);
        } else if (!cz_art_ok((const cz_art_t *)(const void *)stage)) {
            sx_answer(3, SX_NOT_ART, 0);
        } else {
            art_take();
            sx_answer(3, SX_OK, 0);
        }
        rx.on = 0;
        ui.d_head = 1;
        break;
    case 0x04:
        sx_answer(4, SX_OK, CZ_ART_BYTES / SX_PIECE + 1u);
        break;
    case 0x05: {
        static uint8_t b[2u * CZ_WLEN + CZ_NCURVE];
        static int16_t w[CZ_WLEN];
        if (ck.on || rx.on) {
            sx_answer(5, SX_BUSY, 0);
            break;
        }
        if (sx_unpack(p + 4, n - 4u, b, sizeof b) != sizeof b) {
            sx_answer(5, SX_SIZE, 0);
            break;
        }
        for (i = 0; i < CZ_WLEN; i++)
            w[i] = (int16_t)(b[2u * i] | (uint32_t)b[2u * i + 1u] << 8);
        cz_live_wave(w, b + 2u * CZ_WLEN);
        if (!lv.on) {                        /* the first: the artwork's picture scrolls away under what comes */
            lv.on = 1;
            memcpy(live_img, cz_art.img, sizeof live_img);
            app_say("LIVE", "");
            all_dirty();
        }
        lv.t = plat_ms();
        lv.waves++;
        ui.d_strip = 1;
        sx_answer(5, SX_OK, (uint32_t)(cz_st.scan * 1000.0f + 0.5f));   /* the row the sender should read next */
        break;
    }
    case 0x07:
        if (n < 8u || ck.on || rx.on) {
            sx_answer(7, n < 8u ? SX_SIZE : SX_BUSY, 0);
            break;
        }
        cz_live_values(p + 4, 1);
        if (!lv.pen) {
            lv.pen = 1;
            app_say("PEN", "");
            all_dirty();
        }
        lv.pen_t = plat_ms();
        lv.pens++;
        sx_answer(7, SX_OK, (uint32_t)(cz_st.scan * 1000.0f + 0.5f));
        break;
    case 0x08: {                             /* the device list, 28 parameters a frame */
        static uint8_t b[24u + DEV_PART * sizeof(dev_ent_t)];
        uint32_t part = n >= 6u ? p[4] : 255u, total = n >= 6u ? p[5] : 255u, got, cnt;
        if (ck.on) {
            sx_answer(8, SX_BUSY, 0);
            break;
        }
        got = part < 4u && total <= DEV_MAX ? sx_unpack(p + 6, n - 6u, b, sizeof b) : 0u;
        cnt = got >= 24u ? (got - 24u) / sizeof(dev_ent_t) : 0u;
        if (got < 24u || (got - 24u) % sizeof(dev_ent_t) || part * DEV_PART + cnt > total) {
            sx_answer(8, SX_SIZE, 0);
            break;
        }
        if (part && dev.n != total) {
            sx_answer(8, SX_ORDER, 0);
            break;
        }
        if (!part) {
            dev_none();
            memcpy(dev.name, b, sizeof dev.name - 1u);
            dev.n = (uint8_t)total;
        }
        memcpy(&dev.e[part * DEV_PART], b + 24, cnt * sizeof(dev_ent_t));
        for (i = 0; i < dev.n; i++)          /* (parts still to come are plain controllers until they do) */
            if (dev.e[i].kind != CZ_OUT_NRPN)
                dev.e[i].kind = CZ_OUT_CC;
        dev.sum = cz_sum((const uint8_t *)&dev, sizeof dev - 4u);
        if (!dev_ok(&dev)) {
            dev_none();
            sx_answer(8, SX_NOT_ART, 0);
            break;
        }
        set_dirty = 1;
        all_dirty();
        if (!part)
            app_say("DEVICE", total ? dev.name : "NONE");
        sx_answer(8, SX_OK, part);
        break;
    }
    case 0x06: {
        uint8_t b[CZ_IMG_W];
        if (!lv.on || sx_unpack(p + 4, n - 4u, b, sizeof b) != sizeof b)
            break;
        for (i = sizeof live_img; i-- > 4u * CZ_IMG_W;)        /* down two rows (the chip's library has no memmove) */
            live_img[i] = live_img[i - 4u * CZ_IMG_W];
        for (i = 0; i < CZ_IMG_W / 2u; i++) {                                           /* each pixel a 2 x 2 */
            live_img[4u * i] = live_img[4u * i + 2u] = b[2u * i];
            live_img[4u * i + 1u] = live_img[4u * i + 3u] = b[2u * i + 1u];
        }
        memcpy(live_img + 2u * CZ_IMG_W, live_img, 2u * CZ_IMG_W);
        lv.lines++;
        ui.d_pic = 1;
        break;
    }
    default:
        return 0;
    }
    return 1;
}

/* -------------------------------------------------------------------- SAVE --- */
static void keep_start(void)
{
    if (ck.on)
        return;
    if (rx.on) {
        app_say("ARTWORK", "ARRIVING");
        return;
    }
    cz_hold(1);                              /* silence: the flash stops everything for each sector */
    ck.on = 1;
    ck.failed = 0;
    ck.i = 0;
    ck.n = art_builtin ? 0u : (CZ_ART_BYTES + SECTOR - 1u) / SECTOR;
    if (plat_data_erase(KEEP_HEAD))
        ck.failed = 1;
    app_say("SAVING", "");
}

static void keep_step(void)                  /* one sector a frame, so the screen can show it going */
{
    keep_t k;
    uint32_t off, j;
    if (!ck.failed && ck.i < ck.n) {
        const uint8_t *r = (const uint8_t *)&cz_art + ck.i * SECTOR, *f;
        uint32_t len = CZ_ART_BYTES - ck.i * SECTOR;
        if (len > SECTOR)
            len = SECTOR;
        off = KEEP_DATA + ck.i * SECTOR;
        f = plat_data(off);
        if (!f || memcmp(f, r, len)) {       /* (a sector the flash already has is left alone) */
            if (plat_data_erase(off))
                ck.failed = 1;
            for (j = 0; !ck.failed && j < len; j += 256u)
                if (plat_data_write(off + j, r + j, len - j < 256u ? len - j : 256u))
                    ck.failed = 1;
            f = plat_data(off);              /* read it back: it is only kept if the flash really has it */
            if (!f || memcmp(f, r, len))
                ck.failed = 1;
        }
        ck.i++;
        ui.d_head = 1;
        return;
    }
    if (!ck.failed && (!plat_data(KEEP_DEV) || memcmp(plat_data(KEEP_DEV), &dev, sizeof dev))) {   /* the device list */
        if (plat_data_erase(KEEP_DEV))
            ck.failed = 1;
        for (j = 0; !ck.failed && j < sizeof dev; j += 256u)
            if (plat_data_write(KEEP_DEV + j, (const uint8_t *)&dev + j, sizeof dev - j < 256u ? sizeof dev - j : 256u))
                ck.failed = 1;
        if (!plat_data(KEEP_DEV) || memcmp(plat_data(KEEP_DEV), &dev, sizeof dev))
            ck.failed = 1;
    }
    if (!ck.failed) {
        memset(&k, 0, sizeof k);
        k.magic = KEEP_MAGIC;
        k.builtin = art_builtin;
        k.sum = art_builtin ? 0u : cz_sum((const uint8_t *)&cz_art, CZ_ART_BYTES);
        k.hsum = cz_sum((const uint8_t *)&k, sizeof k - 4u);
        if (plat_data_write(KEEP_HEAD, &k, sizeof k) || !plat_data(KEEP_HEAD) ||
            memcmp(plat_data(KEEP_HEAD), &k, sizeof k) || plat_store_save(OBJ_SETTINGS, &cz_set, sizeof cz_set))
            ck.failed = 1;
    }
    ck.on = 0;
    cz_hold(0);
    if (ck.failed) {
        app_say("SAVE", "FAILED");
    } else {
        set_dirty = 0;
        app_say("SAVED", "");
    }
    all_dirty();
}

/* -------------------------------------------------------------------- link --- */
static void link_set(uint32_t alone)
{
    uint32_t k;
    cz_release_all();
    ui.link_now = (uint8_t)alone;
    plat_usb_host((int)alone);
    for (k = 0; k < CZ_NCURVE; k++)
        ui.out_last[k] = 0xFFFFu;
    ui.d_foot = 1;
}

static void link_task(void)
{
    const char *name;
    uint32_t k;
    if (ui.boot_link && plat_ms() > 1500u) { /* ALONE was kept: but a computer that is there keeps the port */
        ui.boot_link = 0;
        if (plat_usb_session())
            app_say("COMPUTER FOUND", "MAC");
        else
            link_set(1);
    }
    switch (plat_usb_host_msg()) {
    case USBH_MSG_ON:
        app_say("ALONE", "LOOKING");
        break;
    case USBH_MSG_OFF:
        app_say("LINK", "MAC");
        break;
    case USBH_MSG_MIDI:
        name = plat_usb_host_name();
        app_say("FOUND", name && name[0] ? name : "A MIDI MACHINE");
        break;
    case USBH_MSG_NOMIDI:
    case USBH_MSG_LOW:
        app_say("NOT A", "MIDI MACHINE");
        break;
    case USBH_MSG_LOST:
        app_say("MACHINE", "GONE");
        break;
    default:
        return;
    }
    for (k = 0; k < CZ_NCURVE; k++)
        ui.out_last[k] = 0xFFFFu;
    ui.d_foot = 1;
}

/* the curves out: each one's height times its depth, sent when it changes, as whatever its OUT says */
static void cc_send(uint32_t num, uint32_t v)
{
    plat_midi_send(0x0Bu | (0xB0u | cz_set.chan) << 8 | num << 16 | v << 24, TO_USB | TO_BLE);
}

static void onote_off(uint32_t k)
{
    if (ui.onote[k]) {
        plat_midi_send(0x08u | (0x80u | cz_set.chan) << 8 | (uint32_t)ui.onote[k] << 16, TO_USB | TO_BLE);
        ui.onote[k] = 0;
    }
}

static void cc_task(void)
{
    uint32_t k;
    if (plat_usb_lost()) {
        cz_release_all();
        for (k = 0; k < CZ_NCURVE; k++) {
            ui.out_last[k] = 0xFFFFu;
            ui.onote[k] = 0;
        }
    }
    for (k = 0; k < CZ_NCURVE; k++) {
        float h = cz_st.cval[k], d = (float)cz_set.cv[k].depth * 0.01f;
        uint32_t v, top;
        if (!cz_st.running || cz_set.cv[k].out != CZ_OUT_NOTES)
            onote_off(k);                    /* stopped, or the curve sent elsewhere: its note is let go */
        if (!cz_st.running || cz_set.cv[k].out == CZ_OUT_OFF || plat_midi_out_room(TO_USB) < 4u)
            continue;
        switch (cz_set.cv[k].out) {
        case CZ_OUT_CC:
        case CZ_OUT_PRESS:
            v = (uint32_t)(h * d * 127.0f + 0.5f);
            v = v > 127u ? 127u : v;
            if (v == ui.out_last[k])
                continue;
            if (cz_set.cv[k].out == CZ_OUT_CC)
                cc_send(cz_set.cv[k].msb, v);
            else
                plat_midi_send(0x0Du | (0xD0u | cz_set.chan) << 8 | v << 16, TO_USB | TO_BLE);
            break;
        case CZ_OUT_NRPN:                    /* the parameter's number, then its value: 14 bits when it needs them */
            top = cz_set.cv[k].max ? cz_set.cv[k].max : 127u;
            v = (uint32_t)(h * d * (float)top + 0.5f);
            v = v > top ? top : v;
            if (v == ui.out_last[k])
                continue;
            cc_send(99, cz_set.cv[k].msb);
            cc_send(98, cz_set.cv[k].lsb);
            cc_send(6, top > 127u ? v >> 7 : v);
            if (top > 127u)
                cc_send(38, v & 127u);
            break;
        case CZ_OUT_BEND:                    /* the middle of the curve is no bend */
            v = (uint32_t)clamp(8192 + (int32_t)((h - 0.5f) * 2.0f * d * 8191.0f), 0, 16383);
            if (v == ui.out_last[k])
                continue;
            plat_midi_send(0x0Eu | (0xE0u | cz_set.chan) << 8 | (v & 127u) << 16 | (v >> 7) << 24, TO_USB | TO_BLE);
            break;
        default:                             /* NOTES: a new height that is a new note plays it */
            v = (uint32_t)cz_curve_note(h, cz_set.cv[k].depth);
            if (v == ui.onote[k])
                continue;
            onote_off(k);
            ui.onote[k] = (uint8_t)v;
            plat_midi_send(0x09u | (0x90u | cz_set.chan) << 8 | v << 16 | 100u << 24, TO_USB | TO_BLE);
            break;
        }
        ui.out_last[k] = (uint16_t)v;
        ui.cc_out++;
    }
}

/* ------------------------------------------------------------------- input --- */
static int32_t lock_note(int32_t note)       /* the nearest note of the artwork's scale, the lower of two as near */
{
    int32_t d;
    if (!cz_set.lock)
        return note;
    for (d = 0; d < 7; d++) {
        if (cz_art.scale >> ((note - d) % 12 + 12) % 12 & 1u)
            return note - d;
        if (cz_art.scale >> ((note + d) % 12) & 1u)
            return note + d;
    }
    return note;
}

static void keys_off(void)                   /* what the keys hold, off here and out there */
{
    uint32_t k;
    for (k = 0; k < NKEYS; k++)
        if (ui.knote[k]) {
            if (cz_set.keys != CZ_KEYS_SELF)
                plat_midi_send(0x08u | (0x80u | cz_set.chan) << 8 | (uint32_t)ui.knote[k] << 16, TO_USB | TO_BLE);
            ui.knote[k] = 0;
        }
    cz_panic();
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(cz_set.octave + d, -2, 2);
    char t[4];
    if (o == cz_set.octave)
        return;
    keys_off();
    cz_set.octave = (int8_t)o;
    t[0] = o < 0 ? '-' : '+';
    t[1] = (char)('0' + (o < 0 ? -o : o));
    t[2] = 0;
    changed();
    app_say("OCTAVE", t);
}

static void button(uint32_t k)
{
    switch (k) {
    case B_OCTDN:
        octave_step(-1);
        break;
    case B_OCTUP:
        octave_step(1);
        break;
    case B_PLAY:
        cz_run(!cz_st.running);
        app_say("CURVES", cz_st.running ? "STOP" : "GO");
        ui.d_foot = 1;
        break;
    case B_FX:
        keys_off();
        cz_set.link ^= 1u;
        ui.boot_link = 0;
        link_set(cz_set.link);
        changed();
        break;
    case B_SEL:
        keys_off();
        cz_set.lock ^= 1u;
        changed();
        app_say(nm("SCALE LOCK"), cz_set.lock ? "ON" : "OFF");
        break;
    case B_ARP:
        cz_set.retrig ^= 1u;
        changed();
        app_say("RETRIG", cz_set.retrig ? "ON" : "OFF");
        break;
    case B_GLO:
        cz_set.hold ^= 1u;
        if (!cz_set.hold)
            cz_release_all();
        changed();
        app_say(nm("HOLD"), cz_set.hold ? "ON" : "OFF");
        break;
    case B_ENV:
        keys_off();
        cz_set.keys = (uint8_t)((cz_set.keys + 1u) % CZ_NKEYS);
        changed();
        app_say("KEYS TO", KEYS_NAME[cz_set.keys]);
        break;
    case B_EDIT:
        cz_set.page = (uint8_t)((cz_set.page + 1u) % NPAGE);
        changed();
        app_say("PAGE", PAGE_NAME[cz_set.page]);
        break;
    case B_SEQ:
        cz_set.plain ^= 1u;
        changed();
        app_say("ATTITUDE", cz_set.plain ? "OFF" : "ON");
        break;
    case B_SAVE:
        keep_start();
        break;
    case B_HOME:
        ui.home_t = plat_ms();               /* acts when held a second */
        break;
    default:
        break;
    }
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, now = plat_ms(), pm = 0;
    int32_t e;
    char t[16];
    touch_poll();                            /* the sensed keys' presses, velocities and pressure */
    keys = touch_keys();
    if (ck.on) {                             /* a SAVE is going: hands off */
        for (k = 0; k < NE; k++)
            (void)plat_enc((int)k);
        ui.keys = keys;
        ui.btn = btn;
        return;
    }
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k, v;
        if ((keys & bit) && !(ui.keys & bit)) {
            int32_t note = clamp(lock_note(53 + (int32_t)k + 12 * cz_set.octave), 1, 127);
            v = touch_vel(k);
            v = v ? v : 1u;
            ui.knote[k] = (uint8_t)note;
            if (cz_set.keys != CZ_KEYS_OUT)
                cz_note(note, v);
            if (cz_set.keys != CZ_KEYS_SELF)
                plat_midi_send(0x09u | (0x90u | cz_set.chan) << 8 | (uint32_t)note << 16 | v << 24, TO_USB | TO_BLE);
        } else if (!(keys & bit) && (ui.keys & bit) && ui.knote[k]) {
            if (cz_set.keys != CZ_KEYS_OUT)
                cz_note(ui.knote[k], 0);
            if (cz_set.keys != CZ_KEYS_SELF)
                plat_midi_send(0x08u | (0x80u | cz_set.chan) << 8 | (uint32_t)ui.knote[k] << 16, TO_USB | TO_BLE);
            ui.knote[k] = 0;
        }
        if ((keys & bit) && touch_pressure(k) > pm)
            pm = touch_pressure(k);
    }
    ui.mod = (uint8_t)pm;
    cz_mod(pm);
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if ((btn & bit) && !(ui.btn & bit))
            button(k);
    }
    if (ui.home_t) {                         /* HOME: held a second brings the built-in artwork back */
        if (btn >> B_HOME & 1u) {
            if (now - ui.home_t >= 1000u) {
                ui.home_t = 0;
                if (rx.on) {
                    app_say("ARTWORK", "ARRIVING");
                } else if (art_builtin) {
                    app_say("ALREADY", "BUILT IN");
                } else {
                    cz_hold(1);
                    cz_builtin();
                    cz_hold(0);
                    art_builtin = 1;
                    theme();
                    changed();
                    all_dirty();
                    app_say("BUILT IN", "ARTWORK");
                }
            }
        } else {
            ui.home_t = 0;
            app_say("HOLD HOME FOR", "BUILT IN");
        }
    }
    for (k = 0; k < NE; k++) {
        if ((e = plat_enc((int)k)) == 0)
            continue;
        switch (k) {
        case EN_SELECT:
            cz_set.page = (uint8_t)clamp((int32_t)cz_set.page + e, 0, (int32_t)NPAGE - 1);
            changed();
            app_say("PAGE", PAGE_NAME[cz_set.page]);
            break;
        case EN_ALGO:
            cz_set.bpm = (uint16_t)clamp((int32_t)cz_set.bpm + e, 40, 240);
            changed();
            int_text(cz_set.bpm, t);
            app_say(cz_st.ext ? "CLOCK LEADS" : nm("TEMPO"), t);
            break;
        case EN_PRESET:
            cz_set.scan = (uint16_t)clamp((int32_t)cz_set.scan + e * 10, 0, 1000);
            changed();
            scan_text(t);
            app_say(nm("SCAN"), t);
            break;
        default:
            par_turn(cz_set.page, k - EN_K1, e);
            break;
        }
    }
    ui.keys = keys;
    ui.btn = btn;
}

static void lights(void)
{
    uint32_t b = 0;
    if (cz_st.running)
        b |= 1u << B_PLAY;
    if (set_dirty && !ck.on)
        b |= 1u << B_SAVE;
    if (ui.link_now)
        b |= 1u << B_FX;
    if (cz_set.lock)
        b |= 1u << B_SEL;
    if (cz_set.retrig)
        b |= 1u << B_ARP;
    if (cz_set.hold)
        b |= 1u << B_GLO;
    if (cz_set.keys)
        b |= 1u << B_ENV;
    if (cz_set.page)
        b |= 1u << B_EDIT;
    if (!cz_set.plain)
        b |= 1u << B_SEQ;
    plat_lights(b, ui.keys, ~b & ((1u << NB) - 1u), 0, 1);
}

void app_input_only(void)
{
    input();
    cc_task();
    lights();
}

/* ----------------------------------------------------------------- drawing --- */
static void header(void)
{
    cv_begin(240, 26, C_BLACK);
    if (ck.on || rx.on) {                    /* a SAVE sector by sector, or the artwork piece by piece */
        int32_t w = ck.on ? (ck.n ? (int32_t)(ck.i * 140u / ck.n) : 140) : (int32_t)(rx.got / (CZ_ART_BYTES / 140u));
        cv_text(8, 5, &FONT_B, ck.on ? "SAVING" : "ARTWORK", C_WHITE);
        cv_rect(90, 7, 142, 12, C_LINE);
        cv_rect(90, 7, w > 142 ? 142 : w, 12, C_HI);
    } else if (plat_ms() < ui.msg_until) {
        int32_t x = cv_text(8, 5, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 5, &FONT_B, ui.msg[1], C_HI);
    } else {
        const char *p = PAGE_NAME[cz_set.page];
        int32_t x = cv_text(8, 5, &FONT_B, APP_NAME, C_WHITE);
        char t[8];
        x = cv_text(x + 8, 9, &FONT_T, lv.on ? "LIVE" : lv.pen ? "PEN" : cz_art.name, lv.on || lv.pen ? C_WHITE : C_AMB);
        int_text((int32_t)plat_cpu_pct(), t);    /* the effort: how much of the processor is in use */
        text_cat(t, "%");
        if (x + 8 + text_w(&FONT_T, t) < 226 - text_w(&FONT_B, p))
            cv_text(x + 8, 9, &FONT_T, t, C_DIM);
        cv_text(232 - text_w(&FONT_B, p), 5, &FONT_B, p, C_HI);
    }
    cv_rect(0, 25, 240, 1, C_LINE);
    cv_blit(0, 0);
}

static void picture(void)                    /* the artwork, and the row that is playing: 240 x 80 */
{
    int32_t y;
    cv_begin(CZ_IMG_W, CZ_IMG_H, C_BLACK);
    memcpy(cv_px, lv.on ? live_img : cz_art.img, sizeof cz_art.img);
    y = lv.on ? (int32_t)(cz_st.scan * (float)(CZ_IMG_H - 1u))
              : cz_art.img_y0 + (int32_t)(cz_st.scan * (float)(cz_art.img_h - 1u));
    if (!lv.on) {                            /* (live: the picture is what has played, newest at the top; only the
                                              * marks at its sides say which row of the moving picture is being read) */
        cv_rect(0, y - 1, 240, 1, C_BLACK);
        cv_rect(0, y, 240, 1, C_WHITE);
        cv_rect(0, y + 1, 240, 1, C_BLACK);
    }
    cv_rect(0, y - 2, 4, 5, C_WHITE);
    cv_rect(236, y - 2, 4, 5, C_WHITE);
    cv_blit(0, 26);
}

static void strip(void)                      /* the wave that is playing, or the page's curve: 240 x 44 */
{
    int32_t x, y, py = 0;
    cv_begin(240, 44, C_BLACK);
    cv_rect(0, 0, 240, 1, C_LINE);
    if (cz_set.page < 2u) {
        int32_t pos = (int32_t)(cz_st.scan * (float)((CZ_ROWS - 1u) * 256u)), r = pos >> 8, m = pos & 255;
        const int16_t *t0 = cz_art.tab[r], *t1 = cz_art.tab[r + 1 < (int32_t)CZ_ROWS ? r + 1 : r];
        if (cz_st.live) {                    /* the newest live wave */
            t0 = t1 = cz_live[1];
            m = 0;
        }
        cv_rect(0, 22, 240, 1, C_LINE);
        for (x = 0; x < 240; x++) {
            int32_t i = x * (int32_t)CZ_WLEN / 240, s = t0[i] + (((t1[i] - t0[i]) * m) >> 8);
            y = 22 - s * 19 / 32768;
            if (x)
                cv_line(x - 1, py, x, y, C_HI);
            py = y;
        }
    } else {
        uint32_t k = cz_set.page - 2u;
        for (x = 0; x < 240; x++) {
            y = 40 - cz_art.curve[k][x * (int32_t)CZ_CLEN / 240] * 36 / 127;
            if (x)
                cv_line(x - 1, py, x, y, C_HI);
            py = y;
        }
        x = (int32_t)(cz_st.cph[k] * 239.0f);    /* where it is, and how high */
        cv_rect(x, 3, 1, 39, C_WHITE);
        y = 40 - (int32_t)(cz_st.cval[k] * 36.0f);
        cv_rect(x - 2, y - 2, 5, 5, C_WHITE);
        if (k >= cz_art.ncurve && !art_builtin)
            cv_text(4, 3, &FONT_T, "NOT IN THE FILE: A STAND-IN", C_GRAY);
        if (cz_set.cv[k].label[0])           /* the parameter it moves on the other machine, by name */
            cv_text(236 - text_w(&FONT_T, cz_set.cv[k].label), 31, &FONT_T, cz_set.cv[k].label, C_AMB);
    }
    cv_blit(0, 106);
}

static void cell(int32_t x, int32_t y, const char *label, const char *value)
{
    cv_text(x + 3, y, &FONT_T, label, C_GRAY);
    cv_text(x + 3, y + 11, &FONT_XS, value, C_HI);
}

static void params(void)                     /* the three knobs that are always there, and the page's four: 240 x 60 */
{
    char t[16];
    uint32_t i;
    cv_begin(240, 60, C_BLACK);
    cv_rect(0, 0, 240, 1, C_LINE);
    int_text(cz_st.ext ? cz_st.ext_bpm : cz_set.bpm, t);
    cell(0, 3, cz_st.ext ? "CLOCK" : nms("TEMPO"), t);
    scan_text(t);
    cell(80, 3, nms("SCAN"), t);
    cell(160, 3, "PAGE", PAGE_NAME[cz_set.page]);
    cv_rect(0, 30, 240, 1, C_LINE);
    for (i = 0; i < 4u; i++) {
        par_text(cz_set.page, i, t);
        cell((int32_t)i * 60, 33, nms(PAR_SHORT[cz_set.page < 2u ? cz_set.page : 2u][i]), t);
    }
    cv_blit(0, 150);
}

static void chip(int32_t x, int32_t y, int32_t w, const char *s, int on)
{
    cv_rect(x, y, w, 15, on ? C_HI : C_LINE);
    cv_text(x + (w - text_w(&FONT_T, s)) / 2, y + 2, &FONT_T, s, on ? C_BLACK : C_GRAY);
}

static void footer(void)                     /* the switches: 240 x 30 */
{
    cv_begin(240, 30, C_BLACK);
    cv_rect(0, 0, 240, 1, C_LINE);
    chip(2, 8, 50, LINK_NAME[ui.link_now], ui.link_now && plat_usb_host_state() == USBH_CONNECTED);
    chip(54, 8, 44, nms("SCALE"), cz_set.lock);
    chip(100, 8, 48, "RETRIG", cz_set.retrig);
    chip(150, 8, 40, nms("HOLD"), cz_set.hold);
    chip(192, 8, 46, cz_st.running ? "GOING" : "STOPPED", cz_st.running);
    cv_blit(0, 210);
}

void app_ui_init(void)
{
    uint32_t k;
    touch_on(1);                             /* velocity and pressure: the keys' readings on */
    lcd_fill(0, 0, 240, 240, C_BLACK);
    memset(&ui, 0, sizeof ui);
    for (k = 0; k < CZ_NCURVE; k++)
        ui.out_last[k] = 0xFFFFu;
    ui.pal_amb = pal[3];
    ui.pal_hi = pal[4];
    ui.boot_link = cz_set.link == CZ_LINK_ALONE;
    theme();
    all_dirty();
}

void app_frame(void)
{
    static uint32_t last_state;
    uint32_t now = plat_ms(), s;
    input();
    cc_task();
    link_task();
    lights();
    speak();
    if (ck.on)
        keep_step();
    if (rx.on && now - rx.t > 3000u) {       /* the sender went quiet half way */
        rx.on = 0;
        app_say("ARTWORK", "CUT SHORT");
    }
    if (lv.on && now - lv.t > 1500u) {       /* the moving picture stopped coming: the artwork again */
        lv.on = 0;
        cz_live_stop();
        app_say("LIVE", "ENDED");
        all_dirty();
    }
    if (lv.pen && now - lv.pen_t > 1500u) {  /* the pen went quiet: the drawn curves again */
        lv.pen = 0;
        cz_live_values(0, 0);
        app_say("PEN", "ENDED");
        all_dirty();
    }
    if ((cz_st.voices || cz_st.running || lv.pen) && now - ui.anim_t >= 66u) {   /* 15 pictures a second while it moves */
        ui.anim_t = now;
        ui.d_pic = ui.d_strip = 1;
    }
    s = (uint32_t)cz_st.running | (uint32_t)cz_st.ext << 1 | (uint32_t)cz_st.ext_bpm << 2 |
        (uint32_t)plat_usb_host_state() << 12 | (uint32_t)(cz_st.voices != 0) << 15;
    if (s != last_state) {
        last_state = s;
        ui.d_par = ui.d_foot = ui.d_pic = ui.d_strip = 1;
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.d_head = 1;
    }
    if (now - ui.cpu_t > 500u) {             /* the effort, twice a second */
        ui.cpu_t = now;
        if (plat_cpu_pct() != ui.cpu_was) {
            ui.cpu_was = plat_cpu_pct();
            ui.d_head = 1;
        }
    }
    if (ui.d_head) {
        ui.d_head = 0;
        header();
    }
    if (ui.d_pic) {
        ui.d_pic = 0;
        picture();
    }
    if (ui.d_strip) {
        ui.d_strip = 0;
        strip();
    }
    if (ui.d_par) {
        ui.d_par = 0;
        params();
    }
    if (ui.d_foot) {
        ui.d_foot = 0;
        footer();
    }
}

#ifdef PLAT_HOST
static int host_fails;

void app_host_reboot(void)                   /* a power cycle: RAM holds nothing */
{
    memset(&cz_art, 0, sizeof cz_art);
    memset(&cz_set, 0, sizeof cz_set);
    memset(&ck, 0, sizeof ck);
    memset(&rx, 0, sizeof rx);
    memset(&lv, 0, sizeof lv);
    memset(&dev, 0, sizeof dev);
    set_dirty = 0;
}

static int db10(float v) { return v < 1e-5f ? -1000 : (int)(200.0f * log10f(v)); }   /* tenths of a dB */

int app_expect(const char *what, int *got)
{
    int k;
    if (!strcmp(what, "octave"))
        *got = cz_set.octave;
    else if (!strcmp(what, "page"))              /* 0 SOUND, 1 PLAY, 2 .. 5 CURVE 1 .. 4 */
        *got = cz_set.page;
    else if (!strcmp(what, "link"))              /* what is kept: 0 MAC, 1 ALONE */
        *got = cz_set.link;
    else if (!strcmp(what, "link_now"))          /* what the port is */
        *got = ui.link_now;
    else if (!strcmp(what, "attitude"))
        *got = !cz_set.plain;
    else if (!strcmp(what, "lock"))
        *got = cz_set.lock;
    else if (!strcmp(what, "retrig"))
        *got = cz_set.retrig;
    else if (!strcmp(what, "hold"))
        *got = cz_set.hold;
    else if (!strcmp(what, "keys"))              /* 0 SELF, 1 OUT, 2 BOTH */
        *got = cz_set.keys;
    else if (!strcmp(what, "chan"))              /* 1 .. 16 */
        *got = cz_set.chan + 1;
    else if (!strcmp(what, "scan"))              /* tenths of a percent */
        *got = cz_set.scan;
    else if (!strcmp(what, "scan_now"))          /* with the curves and the pressure, tenths of a percent */
        *got = (int)(cz_st.scan * 1000.0f + 0.5f);
    else if (!strcmp(what, "bpm"))
        *got = cz_set.bpm;
    else if (!strcmp(what, "detune"))
        *got = cz_set.detune;
    else if (!strcmp(what, "cutoff"))
        *got = cz_set.cutoff;
    else if (!strcmp(what, "reso"))
        *got = cz_set.reso;
    else if (!strcmp(what, "level"))
        *got = cz_set.level;
    else if (!strcmp(what, "attack"))
        *got = cz_set.attack;
    else if (!strcmp(what, "release"))
        *got = cz_set.release;
    else if (sscanf(what, "to%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)
        *got = cz_set.cv[k - 1].to;
    else if (sscanf(what, "cc%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)     /* its controller; 0: not one */
        *got = cz_set.cv[k - 1].out == CZ_OUT_CC ? cz_set.cv[k - 1].msb : 0;
    else if (sscanf(what, "out%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)    /* 0 off, 1 CC, 2 NRPN, 3 bend, 4 pressure, 5 notes */
        *got = cz_set.cv[k - 1].out;
    else if (sscanf(what, "nrpn%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)   /* msb * 128 + lsb */
        *got = cz_set.cv[k - 1].msb * 128 + cz_set.cv[k - 1].lsb;
    else if (sscanf(what, "max%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)
        *got = cz_set.cv[k - 1].max;
    else if (!strcmp(what, "dev_n"))             /* parameters in the device list */
        *got = dev.n;
    else if (sscanf(what, "depth%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)
        *got = cz_set.cv[k - 1].depth;
    else if (sscanf(what, "len%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)   /* beats */
        *got = (int)cz_beats(cz_set.cv[k - 1].len);
    else if (sscanf(what, "phase%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)   /* thousandths of its length */
        *got = (int)(cz_st.cph[k - 1] * 1000.0f);
    else if (sscanf(what, "value%d", &k) == 1 && k >= 1 && k <= (int)CZ_NCURVE)   /* 0 .. 127 */
        *got = (int)(cz_st.cval[k - 1] * 127.0f + 0.5f);
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "voices"))
        *got = cz_st.voices;
    else if (!strcmp(what, "running"))
        *got = cz_st.running;
    else if (!strcmp(what, "ext"))
        *got = cz_st.ext;
    else if (!strcmp(what, "ext_bpm"))
        *got = cz_st.ext_bpm;
    else if (!strcmp(what, "out_db"))
        *got = db10(cz_st.out_level);
    else if (!strcmp(what, "builtin"))
        *got = art_builtin;
    else if (!strcmp(what, "art_scale"))         /* the artwork's pitch classes, bit 0 = C */
        *got = cz_art.scale;
    else if (!strcmp(what, "art_colours"))
        *got = cz_art.ncol;
    else if (!strcmp(what, "art_curves"))
        *got = cz_art.ncurve;
    else if (!strcmp(what, "art_sum"))           /* the low 24 bits of its checksum */
        *got = (int)(cz_sum((const uint8_t *)&cz_art, CZ_ART_BYTES) & 0xFFFFFFu);
    else if (!strcmp(what, "theme"))             /* the screen's value colour, RGB565 */
        *got = pal[4];
    else if (!strcmp(what, "arriving"))
        *got = rx.on;
    else if (!strcmp(what, "sx_status"))         /* the last answer's status (PROTOCOL.md) */
        *got = rx.last_status;
    else if (!strcmp(what, "sx_frames"))
        *got = (int)rx.frames;
    else if (!strcmp(what, "live"))              /* the sound is the live picture's */
        *got = cz_st.live;
    else if (!strcmp(what, "live_on"))           /* live waves are coming */
        *got = lv.on;
    else if (!strcmp(what, "live_waves"))
        *got = (int)lv.waves;
    else if (!strcmp(what, "live_lines"))
        *got = (int)lv.lines;
    else if (!strcmp(what, "pen"))               /* a pen's heights are coming */
        *got = lv.pen;
    else if (!strcmp(what, "pens"))
        *got = (int)lv.pens;
    else if (!strcmp(what, "cc_out"))            /* controllers sent since boot */
        *got = (int)ui.cc_out;
    else if (!strcmp(what, "mod"))
        *got = ui.mod;
    else if (!strcmp(what, "saving"))
        *got = ck.on;
    else
        return 0;
    return 1;
}

/* text WHAT TEXT...: what the screen says. WHAT: msg1, msg2 (the message over the header), page, art (its name)
 * frames FILE [FIRST [COUNT]]: every line of FILE is a SysEx frame in hex (F0 .. F7); each (or COUNT of them from
 * line FIRST, counted from 0) goes to app_sysex as the platform gives one */
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    const char *got = 0, *want;
    char w[64];
    size_t n;
    (void)d;
    if (!strcmp(cmd, "frames")) {
        static char line[4096];
        static uint8_t f[2048];
        FILE *fp = fopen(a, "r");
        uint32_t sent = 0, at = 0, first = (uint32_t)atoi(b), count = c[0] ? (uint32_t)atoi(c) : 0xFFFFFFFFu;
        if (!fp) {
            printf("FAIL frames %s: no such file\n", a);
            host_fails++;
            return 1;
        }
        while (fgets(line, sizeof line, fp)) {
            uint32_t m = 0;
            unsigned v;
            const char *h = line;
            while (m < sizeof f && sscanf(h, "%2x", &v) == 1) {
                f[m++] = (uint8_t)v;
                h += 2;
                while (*h == ' ')
                    h++;
            }
            if (m >= 2u && f[0] == 0xF0u && f[m - 1u] == 0xF7u) {
                if (at >= first && sent < count) {
                    (void)app_sysex(f + 1, m - 2u);
                    sent++;
                }
                at++;
            }
        }
        fclose(fp);
        printf("  frames %s: %u sent\n", a, sent);
        return 1;
    }
    if (strcmp(cmd, "text"))
        return 0;
    if (!strcmp(a, "msg1"))
        got = plat_ms() < ui.msg_until ? ui.msg[0] : "";
    else if (!strcmp(a, "msg2"))
        got = plat_ms() < ui.msg_until ? ui.msg[1] : "";
    else if (!strcmp(a, "page"))
        got = PAGE_NAME[cz_set.page];
    else if (!strcmp(a, "art"))
        got = cz_art.name;
    else if (!strcmp(a, "dev"))                  /* the device list's name */
        got = dev.name;
    else if (!strncmp(a, "label", 5) && a[5] >= '1' && a[5] <= '4')   /* label1 .. label4: a curve's named parameter */
        got = cz_set.cv[a[5] - '1'].label;
    want = strstr(plat_host_line, a);
    want = want ? want + strlen(a) : "";
    while (*want == ' ' || *want == '\t')
        want++;
    snprintf(w, sizeof w, "%s", want);
    for (n = strlen(w); n && (w[n - 1] == '\n' || w[n - 1] == '\r' || w[n - 1] == ' ');)
        w[--n] = 0;
    if (got && !strcmp(got, w)) {
        printf("  ok text %s = \"%s\"\n", a, w);
    } else {
        printf("FAIL text %s: want \"%s\", got \"%s\"\n", a, w, got ? got : "(no such text)");
        host_fails++;
    }
    return 1;
}

int app_host_fails(void) { return host_fails; }
#endif

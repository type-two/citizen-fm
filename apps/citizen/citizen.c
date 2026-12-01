/* SPDX-License-Identifier: MPL-2.0 */
/* CITIZEN's engine (citizen.h). Its own -O2 unit. Everything from cz_render down runs in the audio interrupt.
 *
 * A voice is two oscillators a little apart in pitch, one to each side, reading the artwork's table between two
 * neighbouring waves. The reading is whole-number arithmetic (a 32-bit phase, Q14 between samples, Q8 between waves);
 * the floats are per block and per voice. Nothing here allocates. */
#include "citizen.h"
#include "plat.h"
#include "fastmath.h"

#define FS 44100.0f

cz_set_t cz_set;
cz_state_t cz_st;
cz_art_t cz_art PLAT_POOL;

static volatile uint8_t hold, rel_req, mod_in, run_req = 0xFF;

/* LIVE (citizen.h). The main loop fills live_in and raises live_new; the interrupt takes it at the next block */
int16_t cz_live[2][CZ_WLEN];
static int16_t live_in[CZ_WLEN];
static volatile uint8_t live_new, live_stop, live_cv[CZ_NCURVE];
static uint8_t live_on, live_ending;
static float live_ramp = 1.0f, live_step, live_val[CZ_NCURVE];
static uint32_t live_last;

void cz_live_wave(const int16_t *w, const uint8_t *heights)
{
    uint32_t i;
    if (live_new)                            /* the last one not taken yet: this one is dropped */
        return;
    for (i = 0; i < CZ_WLEN; i++)
        live_in[i] = w[i];
    for (i = 0; i < CZ_NCURVE; i++)
        live_cv[i] = heights[i] > 127u ? 127u : heights[i];
    live_new = 1;
}

void cz_live_stop(void) { live_stop = 1; }

static volatile uint8_t live_vals;       /* the heights come from outside though the wave is the artwork's (a pen) */
void cz_live_values(const uint8_t *heights, int on)
{
    uint32_t i;
    for (i = 0; on && i < CZ_NCURVE; i++)
        live_cv[i] = heights[i] > 127u ? 127u : heights[i];
    live_vals = (uint8_t)(on != 0);
}

uint32_t cz_sum(const uint8_t *p, uint32_t n)
{
    uint32_t h = 2166136261u;
    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

int32_t cz_curve_note(float height, uint32_t depth)
{
    int32_t n = 48 + 12 * cz_set.octave + (int32_t)(height * (float)(depth * 36u) * 0.01f + 0.5f), d;
    n = n < 12 ? 12 : n > 120 ? 120 : n;
    for (d = 0; d < 12; d++)
        if (cz_art.scale >> ((n - d) % 12) & 1u)
            return n - d;
    return n;
}

uint32_t cz_beats(uint32_t len) { return 1u << (len < CZ_NLEN ? len : CZ_NLEN - 1u); }

int cz_art_ok(const cz_art_t *a)
{
    uint32_t k, i;
    if (a->magic != CZ_ART_MAGIC || a->root > 11u || a->ncol > CZ_NCOL || a->ncurve > CZ_NCURVE || a->img_h < 1u ||
        (uint32_t)a->img_y0 + a->img_h > CZ_IMG_H || !(a->scale & 0xFFFu) || a->name[sizeof a->name - 1u])
        return 0;
    for (k = 0; k < CZ_NCURVE; k++)
        for (i = 0; i < CZ_CLEN; i++)
            if (a->curve[k][i] > 127u)
                return 0;
    return 1;
}

/* ------------------------------------------------------------------ voices --- */
typedef struct {
    uint8_t active, gate, note;
    uint32_t ph[2];
    float vel, freq, env;
    uint32_t serial;
} voice_t;
static voice_t voice[CZ_NVOICE];
static uint32_t serial;
static float cph[CZ_NCURVE];             /* the curves' places (the interrupt's own copy) */
static uint8_t cnote[CZ_NCURVE];         /* the note each curve holds while it goes TO NOTES (0: none) */
static uint8_t running;

static void kill_all(void)
{
    uint32_t i;
    for (i = 0; i < CZ_NVOICE; i++)
        voice[i].active = voice[i].gate = 0;
}

static void note_on(int32_t note, uint32_t vel, int played)   /* played: by a key or MIDI, not by a curve */
{
    uint32_t i, pick = CZ_NVOICE, old = 0xFFFFFFFFu, held = 0;
    voice_t *v;
    for (i = 0; i < CZ_NVOICE; i++)
        held += voice[i].active && voice[i].gate;
    for (i = 0; i < CZ_NVOICE; i++)
        if (voice[i].active && voice[i].note == note) {
            if (cz_set.hold && voice[i].gate) {      /* latched: the same key again lets it go */
                voice[i].gate = 0;
                return;
            }
            pick = i;
            break;
        }
    for (i = 0; pick == CZ_NVOICE && i < CZ_NVOICE; i++)
        if (!voice[i].active)
            pick = i;
    if (pick == CZ_NVOICE) {                         /* none free: the oldest that was let go, else the oldest */
        for (i = 0; i < CZ_NVOICE; i++)
            if (!voice[i].gate && voice[i].serial < old) {
                old = voice[i].serial;
                pick = i;
            }
        if (pick == CZ_NVOICE)
            for (i = 0; i < CZ_NVOICE; i++)
                if (voice[i].serial < old) {
                    old = voice[i].serial;
                    pick = i;
                }
        if (pick == CZ_NVOICE)
            pick = 0;
        voice[pick].active = 0;
    }
    v = &voice[pick];
    if (!v->active) {
        v->env = 0.0f;
        v->ph[0] = 0;
        v->ph[1] = 0x40000000u;
    }
    v->active = v->gate = 1;
    v->note = (uint8_t)note;
    v->vel = 0.2f + 0.8f * (float)vel * (1.0f / 127.0f);
    v->freq = 440.0f * fm_exp2f((float)(note - 69) * (1.0f / 12.0f));
    v->serial = ++serial;
    if (played && cz_set.retrig && !held)                      /* the first key of a phrase starts the curves again */
        for (i = 0; i < CZ_NCURVE; i++)
            cph[i] = 0.0f;
}

static void note_let_go(int32_t note)     /* a curve's own note: let go whatever HOLD says */
{
    uint32_t i;
    for (i = 0; i < CZ_NVOICE; i++)
        if (voice[i].active && voice[i].note == note)
            voice[i].gate = 0;
}

static void note_off(int32_t note)
{
    uint32_t i;
    if (cz_set.hold)
        return;
    for (i = 0; i < CZ_NVOICE; i++)
        if (voice[i].active && voice[i].note == note)
            voice[i].gate = 0;
}

/* ------------------------------------------------------------------ events --- */
#define NQ 32u
static uint16_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static uint32_t frames, ext_last, ext_n, ext_idle;

void cz_note(int32_t note, uint32_t vel)
{
    if (nq_w - nq_r >= NQ)
        return;
    nq[nq_w % NQ] = (uint16_t)((uint32_t)(note & 127) << 8 | (vel & 127u));
    nq_w++;
}

void cz_release_all(void) { rel_req = 1; }
void cz_mod(uint32_t v) { mod_in = (uint8_t)(v > 127u ? 127u : v); }
void cz_run(int on) { run_req = (uint8_t)(on != 0); }

static void events_in(void)
{
    uint32_t pkt, i;
    int port;
    if (rel_req) {
        rel_req = 0;
        for (i = 0; i < CZ_NVOICE; i++)
            voice[i].gate = 0;
    }
    if (run_req != 0xFFu) {
        running = run_req;
        run_req = 0xFF;
    }
    while (nq_r != nq_w) {
        uint32_t e = nq[nq_r % NQ];
        nq_r++;
        if (e & 127u)
            note_on((int32_t)(e >> 8), e & 127u, 1);
        else
            note_off((int32_t)(e >> 8));
    }
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (st == 0xF8u) {                   /* clock: the curves keep the other machine's time */
            if (cz_st.ext && ++ext_n >= 24u) {
                uint32_t dt = frames - ext_last;
                if (ext_last && dt > 4000u)
                    cz_st.ext_bpm = (uint16_t)(60.0f * FS / (float)dt + 0.5f);
                ext_last = frames;
                ext_n = 0;
            }
            cz_st.ext = 1;
            ext_idle = 0;
            if (running)
                for (i = 0; i < CZ_NCURVE; i++) {
                    cph[i] += 1.0f / (24.0f * (float)cz_beats(cz_set.cv[i].len));
                    if (cph[i] >= 1.0f)
                        cph[i] -= 1.0f;
                }
        } else if (st == 0xFAu) {            /* Start: from the top, in step */
            for (i = 0; i < CZ_NCURVE; i++)
                cph[i] = 0.0f;
            running = 1;
            cz_st.ext = 1;
            ext_idle = 0;
            ext_last = ext_n = 0;
        } else if (st == 0xFBu) {
            running = 1;
        } else if (st == 0xFCu) {
            running = 0;
        } else if ((st & 0xF0u) == 0x90u && d2) {
            note_on((int32_t)d1, d2, 1);
        } else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u) {
            note_off((int32_t)d1);
        } else if ((st & 0xF0u) == 0xB0u && d1 == 1u) {          /* the mod wheel is the scan */
            cz_set.scan = (uint16_t)(d2 * 1000u / 127u);
        } else if ((st & 0xF0u) == 0xB0u && d1 >= 120u) {
            kill_all();
        }
    }
}

/* ------------------------------------------------------------------ render --- */
static float gain_now, modf, scan_was, f1l, f2l, f1r, f2r;

static void voice_run(voice_t *v, float *bl, float *br, uint32_t n, const int16_t (*tab)[CZ_WLEN], int32_t rows,
                      int32_t pos0, int32_t dpos, float pitch, float att, float rel)
{
    const float det = (float)cz_set.detune * 0.0001f;
    const uint32_t inc0 = (uint32_t)(v->freq * pitch * (1.0f - det) * (4294967296.0f / FS));
    const uint32_t inc1 = (uint32_t)(v->freq * pitch * (1.0f + det) * (4294967296.0f / FS));
    uint32_t p0 = v->ph[0], p1 = v->ph[1], i;
    int32_t pos = pos0;                      /* the scan, Q8 rows, moving through the block */
    float e = v->env, step = v->gate ? att : -rel, g = v->vel * (1.0f / 32768.0f);
    for (i = 0; i < n; i++) {
        const int16_t *t0 = tab[pos >> 8], *t1 = tab[(pos >> 8) + 1 < rows ? (pos >> 8) + 1 : (pos >> 8)];
        const int32_t rm = pos & 255;
        uint32_t k = p0 >> 24;
        int32_t f = (int32_t)(p0 >> 10 & 0x3FFFu), a, b, s0, s1;
        a = t0[k] + (((t0[(k + 1u) & 255u] - t0[k]) * f) >> 14);
        b = t1[k] + (((t1[(k + 1u) & 255u] - t1[k]) * f) >> 14);
        s0 = a + (((b - a) * rm) >> 8);
        k = p1 >> 24;
        f = (int32_t)(p1 >> 10 & 0x3FFFu);
        a = t0[k] + (((t0[(k + 1u) & 255u] - t0[k]) * f) >> 14);
        b = t1[k] + (((t1[(k + 1u) & 255u] - t1[k]) * f) >> 14);
        s1 = a + (((b - a) * rm) >> 8);
        e += step;
        e = e > 1.0f ? 1.0f : e < 0.0f ? 0.0f : e;
        bl[i] += ((float)s0 * 0.8f + (float)s1 * 0.2f) * e * g;
        br[i] += ((float)s1 * 0.8f + (float)s0 * 0.2f) * e * g;
        p0 += inc0;
        p1 += inc1;
        pos += dpos;
    }
    v->ph[0] = p0;
    v->ph[1] = p1;
    v->env = e;
    if (!v->gate && e <= 0.0f)
        v->active = 0;
}

/* the artwork's wave at the scan, as one wave: where LIVE starts from and where it ends */
static void art_wave(float scan, int16_t *w)
{
    int32_t pos = (int32_t)(fm_clampf(scan, 0.0f, 1.0f) * (float)((CZ_ROWS - 1u) * 256u)), r = pos >> 8, m = pos & 255;
    const int16_t *t0 = cz_art.tab[r], *t1 = cz_art.tab[r + 1 < (int32_t)CZ_ROWS ? r + 1 : r];
    uint32_t i;
    for (i = 0; i < CZ_WLEN; i++)
        w[i] = (int16_t)(t0[i] + (((t1[i] - t0[i]) * m) >> 8));
}

/* LIVE, once a block: a new wave taken, or the way back to the artwork begun */
static void live_block(uint32_t n, float scan)
{
    uint32_t i;
    int32_t m;
    (void)n;
    if (!live_new && !(live_stop && live_on && !live_ending)) {
        live_stop = 0;
        return;
    }
    if (!live_on) {                          /* the first: from the artwork's wave */
        art_wave(scan_was, cz_live[0]);
        live_step = 1.0f / (0.08f * FS);
    } else {                                 /* from wherever it had got to between the last two */
        uint32_t dt = frames - live_last;
        m = (int32_t)(live_ramp * 256.0f);
        for (i = 0; i < CZ_WLEN; i++)
            cz_live[0][i] = (int16_t)(cz_live[0][i] + (((cz_live[1][i] - cz_live[0][i]) * m) >> 8));
        if (dt < 880u)                       /* the time between waves is the time to get there: 20 to 250 ms */
            dt = 880u;
        if (dt > 11025u)
            dt = 11025u;
        live_step = 1.0f / (float)dt;
    }
    if (live_new) {
        for (i = 0; i < CZ_WLEN; i++)
            cz_live[1][i] = live_in[i];
        live_ending = 0;
        live_new = 0;
    } else {                                 /* stopping: its last wave is the artwork's */
        art_wave(scan, cz_live[1]);
        live_ending = 1;
        live_step = 1.0f / (0.08f * FS);
    }
    live_stop = 0;
    live_on = 1;
    live_ramp = 0.0f;
    live_last = frames;
}

void cz_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static float bl[256], br[256];
    float gain = (float)master_q12 * (1.0f / 4096.0f), scan, cut, lv, pitch = 1.0f, att, rel, pk;
    uint32_t i, k, nv = 0;
    int32_t pos0, pos1;
    if (n > 256u)
        n = 256u;
    if (hold) {
        for (i = 0; i < 2u * n; i++)
            lr[i] = 0;
        kill_all();
        live_on = live_ending = 0;           /* (the artwork may be changing under it) */
        live_new = live_stop = 0;
        live_vals = 0;
        cz_st.voices = cz_st.live = 0;
        cz_st.out_level = 0.0f;
        return;
    }
    frames += n;
    events_in();
    if (cz_st.ext && (ext_idle += n) > 22050u) {     /* the clock went away: its own tempo again */
        cz_st.ext = 0;
        cz_st.ext_bpm = 0;
        ext_last = ext_n = 0;
    }
    for (i = 0; i < n; i++)
        bl[i] = br[i] = 0.0f;

    /* the curves: on, by its own tempo unless another machine's clock moves them (events_in) */
    scan = (float)cz_set.scan * 0.001f;
    cut = (float)cz_set.cutoff;
    lv = (float)cz_set.level * 0.01f;
    live_block(n, (float)cz_set.scan * 0.001f);
    for (k = 0; k < CZ_NCURVE; k++) {
        float x, v, d = (float)cz_set.cv[k].depth * 0.01f;
        uint32_t j;
        if (running && !cz_st.ext) {
            cph[k] += (float)n * (1.0f / FS) * (float)cz_set.bpm * (1.0f / 60.0f) / (float)cz_beats(cz_set.cv[k].len);
            if (cph[k] >= 1.0f)
                cph[k] -= fm_floorf(cph[k]);
        }
        x = cph[k] * (float)CZ_CLEN;
        j = (uint32_t)x;
        x -= (float)j;
        v = ((float)cz_art.curve[k][j & 255u] * (1.0f - x) + (float)cz_art.curve[k][(j + 1u) & 255u] * x) * (1.0f / 127.0f);
        if ((live_on && !live_ending) || live_vals) {   /* a live picture's movement, or a pen, stands in for the drawn curve */
            live_val[k] += ((float)live_cv[k] * (1.0f / 127.0f) - live_val[k]) * 0.12f;
            v = live_val[k];
        } else {
            live_val[k] = v;
        }
        cz_st.cph[k] = cph[k];
        cz_st.cval[k] = v;
        if (cz_set.cv[k].to == CZ_TO_NOTES && (running || (live_on && !live_ending) || live_vals)) {
            int32_t nt = cz_curve_note(v, cz_set.cv[k].depth);   /* a new height that is a new note plays it */
            if (nt != cnote[k]) {
                if (cnote[k])
                    note_let_go(cnote[k]);
                note_on(nt, 100u, 0);
                cnote[k] = (uint8_t)nt;
            }
        } else if (cnote[k]) {               /* stopped, or the curve sent elsewhere: its note is let go */
            note_let_go(cnote[k]);
            cnote[k] = 0;
        }
        switch (cz_set.cv[k].to) {
        case CZ_TO_SCAN:
            scan += v * d;
            break;
        case CZ_TO_CUTOFF:
            cut += v * d * 100.0f;
            break;
        case CZ_TO_PITCH:                    /* up to an octave either side of where it was */
            pitch *= fm_exp2f((v - 0.5f) * 2.0f * d);
            break;
        case CZ_TO_LEVEL:
            lv *= 1.0f - d + v * d;
            break;
        default:
            break;
        }
    }
    modf += ((float)mod_in * (1.0f / 127.0f) - modf) * 0.2f;
    scan = fm_clampf(scan + modf * 0.5f, 0.0f, 1.0f);
    pos1 = (int32_t)(scan * (float)((CZ_ROWS - 1u) * 256u));
    pos0 = (int32_t)(scan_was * (float)((CZ_ROWS - 1u) * 256u));
    scan_was = scan;
    cz_st.scan = scan;
    att = 1.0f / (0.002f * fm_exp2f((float)cz_set.attack * 0.1f) * FS);
    rel = 1.0f / (0.005f * fm_exp2f((float)cz_set.release * 0.0966f) * FS);

    if (live_on) {                           /* between the last live wave and the newest */
        float r0 = live_ramp, r1 = live_ramp + live_step * (float)n;
        if (r1 > 1.0f)
            r1 = 1.0f;
        live_ramp = r1;
        pos0 = (int32_t)(r0 * 256.0f);
        pos1 = (int32_t)(r1 * 256.0f);
        for (i = 0; i < CZ_NVOICE; i++)
            if (voice[i].active)
                voice_run(&voice[i], bl, br, n, cz_live, 2, pos0, (pos1 - pos0) / (int32_t)n, pitch, att, rel);
        if (live_ending && r1 >= 1.0f)       /* back on the artwork's own wave: the table again */
            live_on = live_ending = 0;
    } else {
        for (i = 0; i < CZ_NVOICE; i++)
            if (voice[i].active)
                voice_run(&voice[i], bl, br, n, cz_art.tab, (int32_t)CZ_ROWS, pos0, (pos1 - pos0) / (int32_t)n, pitch,
                          att, rel);
    }

    /* one low-pass for all of it */
    if (cut < 99.5f) {
        float g = fm_tanf(FM_PI * 60.0f * fm_exp2f(cut * 0.0823f) * (1.0f / FS));
        float q = 2.0f - 1.9f * (float)cz_set.reso * 0.01f;
        float a1 = 1.0f / (1.0f + g * (g + q)), a2 = g * a1, a3 = g * a2;
        for (i = 0; i < n; i++) {
            float v3 = bl[i] - f2l, v1 = a1 * f1l + a2 * v3, v2 = f2l + a2 * f1l + a3 * v3;
            f1l = 2.0f * v1 - f1l;
            f2l = 2.0f * v2 - f2l;
            bl[i] = v2;
            v3 = br[i] - f2r;
            v1 = a1 * f1r + a2 * v3;
            v2 = f2r + a2 * f1r + a3 * v3;
            f1r = 2.0f * v1 - f1r;
            f2r = 2.0f * v2 - f2r;
            br[i] = v2;
        }
        f1l = fm_flush(f1l);
        f2l = fm_flush(f2l);
        f1r = fm_flush(f1r);
        f2r = fm_flush(f2r);
    } else {
        f1l = f2l = f1r = f2r = 0.0f;
    }

    /* the level, and a soft ceiling */
    lv *= 0.45f;
    pk = cz_st.out_level * 0.97f;
    for (i = 0; i < n; i++) {
        float l = fm_clampf(bl[i] * lv, -1.5f, 1.5f), r = fm_clampf(br[i] * lv, -1.5f, 1.5f);
        l -= l * l * l * (4.0f / 27.0f);
        r -= r * r * r * (4.0f / 27.0f);
        if (l > pk)
            pk = l;
        else if (-l > pk)
            pk = -l;
        gain_now += (gain - gain_now) * 0.004f;
        lr[2u * i] = (int32_t)(l * gain_now * 8300000.0f);
        lr[2u * i + 1u] = (int32_t)(r * gain_now * 8300000.0f);
    }
    cz_st.out_level = pk;
    for (i = 0; i < CZ_NVOICE; i++)
        nv += voice[i].active;
    cz_st.voices = (uint8_t)nv;
    cz_st.running = running;
    cz_st.live = (uint8_t)(live_on && !live_ending);
}

void cz_panic(void) { kill_all(); }
void cz_hold(int on) { hold = (uint8_t)(on != 0); }

/* ------------------------------------------------------ the built-in artwork --- */
/* What plays before any file has been sent: 64 waves of 16 harmonics under a formant that climbs from the top row to
 * the bottom, four plain curves (a ramp, a triangle, a sine, eight steps), every pitch class, and a picture that is
 * the waves themselves, each row's samples as brightness. Main loop, with the interrupt held off (cz_hold). */
void cz_builtin(void)
{
    static const uint8_t STEP[8] = {20, 96, 48, 127, 0, 72, 110, 36};
    static const char NAME[] = "BUILT IN";
    static float sn[CZ_WLEN];
    uint32_t r, i, k;
    uint8_t *z = (uint8_t *)&cz_art;
    for (i = 0; i < sizeof cz_art; i++)
        z[i] = 0;
    for (i = 0; i < CZ_WLEN; i++)
        sn[i] = fm_sinf((float)i * (FM_TWO_PI / (float)CZ_WLEN) - FM_PI);   /* (the sine half a turn on: -sin) */
    for (r = 0; r < CZ_ROWS; r++) {
        static float w[CZ_WLEN];
        float peak = 0.001f, fo = 1.0f + (float)r * (13.0f / (float)(CZ_ROWS - 1u));
        for (i = 0; i < CZ_WLEN; i++)
            w[i] = 0.0f;
        for (k = 1; k <= 16u; k++) {
            float d = ((float)k - fo) * 0.6f, a = (0.25f + 1.6f / (1.0f + d * d)) / (float)k;
            for (i = 0; i < CZ_WLEN; i++)
                w[i] -= a * sn[(i * k) & 255u];
        }
        for (i = 0; i < CZ_WLEN; i++)
            if (fm_fabsf(w[i]) > peak)
                peak = fm_fabsf(w[i]);
        for (i = 0; i < CZ_WLEN; i++)
            cz_art.tab[r][i] = (int16_t)(w[i] / peak * 29000.0f);
    }
    for (i = 0; i < CZ_CLEN; i++) {
        cz_art.curve[0][i] = (uint8_t)(i / 2u);
        cz_art.curve[1][i] = (uint8_t)(i < 128u ? i : 255u - i);
        cz_art.curve[2][i] = (uint8_t)(63.5f - 63.5f * sn[i]);
        cz_art.curve[3][i] = STEP[i / 32u];
    }
    for (r = 0; r < CZ_IMG_H; r++)
        for (i = 0; i < CZ_IMG_W; i++) {
            uint32_t b = (uint32_t)(cz_art.tab[r * CZ_ROWS / CZ_IMG_H][i * CZ_WLEN / CZ_IMG_W] + 32768) >> 8;
            uint32_t c = (b >> 3) << 11 | ((b * 3u / 4u) >> 2) << 5 | (b / 5u) >> 3;
            cz_art.img[2u * (r * CZ_IMG_W + i)] = (uint8_t)(c >> 8);
            cz_art.img[2u * (r * CZ_IMG_W + i) + 1u] = (uint8_t)c;
        }
    cz_art.magic = CZ_ART_MAGIC;
    cz_art.scale = 0xFFFu;
    cz_art.img_h = (uint8_t)CZ_IMG_H;
    for (i = 0; NAME[i]; i++)
        cz_art.name[i] = NAME[i];
}

void cz_init(void)
{
    uint32_t i;
    for (i = 0; i < CZ_NCURVE; i++)
        cph[i] = 0.0f;
    running = 0;
}

/* Tape clip editor core: see te.h. Copyright (C) 2026 pcppcp (op1r-src tape/te.c, op1r 81); kennel changes Copyright (C)
 * 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission.
 * Keys while open (tapeedit.c): PLAY play / pause (ends at the selection end), STOP stop (head back), < / > the head to
 * the previous / next detected peak (Shift: the last moved marker), blue / green selection start / end (Shift: fine),
 * white zoom (Shift: move the selection), red scrub (heard; Shift: scroll), red push play / pause; T1 trim, T2 cut,
 * T3 norm, T4 fade mode (T1 ok, T2 in / out / both, T3 lin / pow, T4 cancel, blue = length); Shift + T1 zero,
 * Shift + T2 rev, Shift + T3 gain mode (red = dB, T3 invert on / off, T1 ok, T4 cancel), Shift + T4 dc; Shift + drop
 * dup mode (red = copies x1..x16 / fill, T1 ok, T4 cancel). */
#include "te.h"

static int16_t lib_direct_rb[2*TE_STEP];
static te_state te = { .t = -1 };
static te_span cl[64]; static int ncl;
static int32_t rd_blk = -2; static const int16_t *rd_p;           /* the buffer last found (one search per 16 k samples) */                           /* the track's clips inside the window */

/* ---- helpers ---- */
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static int16_t sat(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
static void rows_refresh(void)
{
    te_span all[64]; int n = te_clips(te.t, all, 64);
    ncl = 0;
    for (int i = 0; i < n && ncl < 64; i++) if (all[i].b > te.a0 && all[i].a < te.a1) cl[ncl++] = all[i];
}
int te_covered(int32_t s) { for (int i = 0; i < ncl; i++) if (s >= cl[i].a && s < cl[i].b) return 1; return 0; }
void te_sel_range(int32_t *a, int32_t *b)
{
    if (te.s1 > te.s0) { *a = te.s0; *b = te.s1; } else { *a = te.a0; *b = te.a1; }
}
int te_busy(void) { return te.job != TE_J_NONE; }

/* Single-core OP-1: main owns the buffers. Gfx and audio each have one
   non-reentrant callback. Never wait for a preempted reader or free under it. */
static volatile int te_drawing,te_mixing,te_retiring,te_building;
#define TE_FENCE() __asm__ volatile ("" ::: "memory")
static void te_collect(void);

int te_open(int t, int32_t head)
{
    te_collect();
    if(te_retiring||te_building||te.t>=0)return 2;
    te_span all[64]; int n = te_clips(t, all, 64), k = -1;
    for (int i = 0; i < n; i++) if (head >= all[i].a && head < all[i].b) { k = i; break; }
    if (k < 0) {                                                 /* in a gap: the nearest clip within 2 s */
        int32_t best = 2 * 44100 + 1;
        for (int i = 0; i < n; i++) {
            const int32_t d = head < all[i].a ? all[i].a - head : head - all[i].b + 1;
            if (d < best) { best = d; k = i; }
        }
        if (k < 0) return 1;                                     /* no clip near the head */
    }
    const int32_t npk = (all[k].b - all[k].a + TE_PK - 1) / TE_PK;
    if(npk<=0||npk>(TE_MAXLEN+TE_PK-1)/TE_PK)return 1;
    te_building=1; TE_FENCE();
    rd_blk = -2; rd_p = 0;
    te.pk = te_alloc((unsigned)npk * 2); te.pk_lo=te_alloc((unsigned)npk*2); te.rb = te_alloc(TE_RB * TE_STEP * 2);
    // Browser preview is closed before Loop Tools opens.
    te.buf = te_alloc(TE_STEP*2);
    te.ubuf = te_alloc(TE_STEP*2);
    if (!te.pk || !te.pk_lo || !te.rb || !te.buf || !te.ubuf) { te_close(); return 2; }
    te.t = (int8_t)t; te.a0 = all[k].a; te.a1 = all[k].b;
    te.s0 = te.s1 = 0; te.head = te.play_from = clampi(head, te.a0, te.a1 - 1); te.last = 0;
    te.manual_max=0; te.v0 = te.a0; te.vlen = te.a1 - te.a0;
    te.play = 0; te.scrub = 0; te.hfrac = 0;
    te.npk = npk; te.pk_done = 0; te.non = 0;
    for (int i = 0; i < te.npk; i++) te.pk[i] = te.pk_lo[i]=0;
    for (int i = 0; i < TE_RB; i++) te.rb_at[i] = -1;
    te.mode = TE_M_EDIT; te.msg = 0;
    if (!te.fd_pct) te.fd_pct = 100;
    rows_refresh();
    te.job = TE_J_SCAN; te.jpos = te.a0;
    TE_FENCE(); te_building=0;
    return 0;
}
void te_close(void)
{
    te_retiring=1; TE_FENCE();
    te.play = 0; te.scrub = 0; te.t = -1; te.job = TE_J_NONE;
    te_building=0;
    te_collect();
}
static void te_collect(void){
    if(!te_retiring||te_drawing||te_mixing)return;
    TE_FENCE();
    if (te.pk) te_free(te.pk);
    if (te.pk_lo)te_free(te.pk_lo);te.pk_lo=0;
    if (te.rb) te_free(te.rb);
    if (te.buf) te_free(te.buf);
    if (te.ubuf) te_free(te.ubuf);
    te.pk = te.rb = te.buf = te.ubuf = 0; te.npk = te.pk_done = 0;
    rd_blk=-2;rd_p=0;
    TE_FENCE();te_retiring=0;
}

/* ---- detected peaks (from the peak table): onsets as the sample editor's tr, at 256-sample resolution ---- */
static void onsets(void)
{
    te.non = 0;
    int32_t last = -100;
    for (int i = 2; i < te.npk && te.non < TE_MAXON; i++) {
        int32_t p=te.pk[i]>-te.pk_lo[i]?te.pk[i]:-te.pk_lo[i];int32_t b=te.pk[i-1]>-te.pk_lo[i-1]?te.pk[i-1]:-te.pk_lo[i-1];int32_t c=te.pk[i-2]>-te.pk_lo[i-2]?te.pk[i-2]:-te.pk_lo[i-2];if(c>b)b=c;
        if (p >= 1036 && p >= 4 * b && i - last >= 8) { te.on[te.non++] = te.a0 + i * TE_PK; last = i; }
    }
}
int te_next_peak(int32_t from, int dir)
{
    if (dir > 0) { for (int i = 0; i < te.non; i++) if (te.on[i] > from) return te.on[i]; }
    else for (int i = te.non - 1; i >= 0; i--) if (te.on[i] < from) return te.on[i];
    return -1;
}

/* ---- peaks of a block just read / written (whole 256-sample buckets: blocks start on a bucket) ---- */
static void peaks_of(int32_t pos, const int16_t *d, int n)
{
    for (int i = 0; i < n; i += TE_PK) {
        int hi=0,lo=0,e=i+TE_PK<n?i+TE_PK:n;
        for(int k=i;k<e;k++){if(d[k]>hi)hi=d[k];if(d[k]<lo)lo=d[k];}
        int32_t j=(pos+i-te.a0)/TE_PK;
        if(j>=0&&j<te.npk){te.pk[j]=hi;te.pk_lo[j]=lo;}

    }
}

/* ---- row tools: trim, cut (silence). The clip rows only; undo (kennel's) keeps them ---- */
int te_trim(void)
{
    if (te_busy() || te.s1 <= te.s0) return 0;
    te_span old[64]; int n = ncl; for (int i = 0; i < n; i++) old[i] = cl[i];
    te_edit(1, te.t, 0, 0);
    for (int i = 0; i < n; i++) {
        te_clip_del(te.t, old[i].a, old[i].b);
        int32_t a = old[i].a > te.s0 ? old[i].a : te.s0, b = old[i].b < te.s1 ? old[i].b : te.s1;
        if (b > a) te_clip_add(te.t, a, b);
    }
    te_edit(0, te.t, 0, 0);
    rows_refresh();
    te.msg = "trim";
    return 1;
}
int te_cut(void)
{
    if (te_busy() || te.s1 <= te.s0) return 0;
    te_span old[64]; int n = ncl; for (int i = 0; i < n; i++) old[i] = cl[i];
    te_edit(1, te.t, 0, 0);
    for (int i = 0; i < n; i++) {
        if (old[i].b <= te.s0 || old[i].a >= te.s1) continue;
        te_clip_del(te.t, old[i].a, old[i].b);
        if (te.s0 > old[i].a) te_clip_add(te.t, old[i].a, te.s0);
        if (te.s1 < old[i].b) te_clip_add(te.t, te.s1, old[i].b);
    }
    te_edit(0, te.t, 0, 0);
    rows_refresh();
    te.msg = "cut";
    return 1;
}

/* ---- audio tools: jobs ---- */
/* Duplicate: te.dup_n copies of the selection [s0, s1) written straight after it, over what follows, up to the clip end
 * (TE_DUP_FILL: to the clip end). The source is never written; the edit report (one tape-undo step) covers [s1, end)
 * only. Seams: each copy's first X samples cross-fade from the audio that followed the selection (so the copy carries on
 * from where the previous one ended), the last X samples into the audio that stays after the copies; X = min(64, len / 4). */
static int16_t dup_xc[TE_DUP_X], dup_xe[TE_DUP_X];                 /* the original after s1, the original before end */
int32_t te_dup_end(void)
{
    if (te.s1 <= te.s0 || te.s1 >= te.a1) return te.s1;
    const int64_t e = te.dup_n >= TE_DUP_FILL ? te.a1 : te.s1 + (int64_t)(te.dup_n ? te.dup_n : 1) * (te.s1 - te.s0);
    return (int32_t)(e > te.a1 ? te.a1 : e);
}
static void orig_read(int32_t s, int16_t *d, int32_t n)           /* samples as heard before the edit (cut gaps silent) */
{
    if (!te_io_read(te.t, s, d, n)) for (int32_t i = 0; i < n; i++) d[i] = 0;
    for (int32_t i = 0; i < n; i++) if (s + i >= te.a1 || !te_covered(s + i)) d[i] = 0;
}
static void dup_rows(int32_t a, int32_t b)                         /* a cut gap in [a, b): one row over [a, b) and the rows it touches */
{
    int32_t c = a;
    for (int i = 0; i < ncl && c < b; i++) { if (cl[i].b <= c) continue; if (cl[i].a > c) break; c = cl[i].b; }
    if (c >= b) return;                                            /* all covered: rows unchanged */
    te_span old[64]; int n = 0; int32_t lo = a, hi = b;
    for (int i = 0; i < ncl; i++) if (cl[i].b >= a && cl[i].a <= b) { old[n++] = cl[i]; if (cl[i].a < lo) lo = cl[i].a; if (cl[i].b > hi) hi = cl[i].b; }
    if (te_clip_add(te.t, lo, hi)) return;
    for (int i = 0; i < n; i++) te_clip_del(te.t, old[i].a, old[i].b);
}
static int dup_start(void)
{
    if (te.s1 <= te.s0) { te.msg = "select first"; return 0; }
    const int32_t a = te.s1, b = te_dup_end(), len = te.s1 - te.s0, x = len / 4 < TE_DUP_X ? len / 4 : TE_DUP_X;
    if (b <= a) { te.msg = "no room"; return 0; }
    te_edit(1, te.t, a, b);
    orig_read(a, dup_xc, x); orig_read(b - x, dup_xe, x);
    if (len <= TE_STEP) orig_read(te.s0, te.ubuf, len);           /* a short selection: read once, copied from memory */
    dup_rows(a, b); rows_refresh();
    te.ja = a; te.jb = b; te.jparam = len; te.pass = 2; te.jpos = a; te.job = TE_J_DUP;
    return 1;
}
static int dup_step(void)
{
    const int32_t a = te.ja, b = te.jb, len = te.jparam, src = a - len, x = len / 4 < TE_DUP_X ? len / 4 : TE_DUP_X;
    const int32_t base = te.a0 + (te.jpos - te.a0) / TE_PK * TE_PK;   /* whole peak buckets, as job_step */
    if (base >= b) return 0;
    int32_t end = base + TE_STEP; if (end > te.a1) end = te.a1;
    const int n = end - base;
    if (!te_io_read(te.t, base, te.buf, n)) { te.msg = "read failed"; return 0; }
    const int32_t lo = a > base ? a : base, hi = b < end ? b : end;
    for (int32_t s = lo; s < hi; ) {                               /* pieces that are contiguous in the source */
        const int32_t off = (s - a) % len, m = len - off < hi - s ? len - off : hi - s;
        int16_t *d = te.buf + (s - base);
        if (len <= TE_STEP) for (int32_t i = 0; i < m; i++) d[i] = te.ubuf[off + i];
        else {
            if (!te_io_read(te.t, src + off, d, m)) { te.msg = "read failed"; return 0; }
            for (int32_t i = 0; i < m; i++) if (!te_covered(src + off + i)) d[i] = 0;
        }
        for (int32_t k = off; k < x && k < off + m; k++) d[k - off] = (int16_t)((dup_xc[k] * (x - k) + d[k - off] * k) / x);
        s += m;
    }
    if (b < te.a1) for (int32_t s = b - x > lo ? b - x : lo; s < hi; s++) {   /* the last copy's end into what stays after it */
        const int32_t e = b - 1 - s; int16_t *d = &te.buf[s - base];
        *d = (int16_t)((*d * e + dup_xe[x - 1 - e] * (x - e)) / x);
    }
    if (hi > lo && !te_io_write(te.t, lo, te.buf + (lo - base), hi - lo)) { te.msg = "write failed"; return 0; }
    peaks_of(base, te.buf, n);
    for (int i = 0; i < TE_RB; i++) if (te.rb_at[i] >= base - TE_STEP && te.rb_at[i] < end) te.rb_at[i] = -1;
    te.jpos = end;
    return end < b;
}
int te_tool(int job)
{
    if (te_busy() || te.pk_done < te.a1 - te.a0) return 0;
    int32_t a, b; te_sel_range(&a, &b);
    a = clampi(a, te.a0, te.a1); b = clampi(b, te.a0, te.a1);
    if (b <= a) return 0;
    if (job == TE_J_DUP) return dup_start();
    te_edit(1, te.t, a, b);
    te.ja = a; te.jb = b; te.pass = job == TE_J_NORM || job == TE_J_DC ? 1 : 2; te.jacc = 0; te.jpeak = 0;
    te.jpos = a; te.job = (uint8_t)job;
    te.jfade = te.fd_shape; te.jcurve = te.fd_curve; te.jparam = te.fd_pct; te.jinv = te.inv;
    return 1;
}
static int32_t gain_q16(int db2)                                  /* 10^(db2 / 40), Q16 */
{
    int64_t g = 65536;
    const int64_t up = 69419, dn = 61870;                          /* +-0.5 dB */
    for (int i = 0; i < (db2 < 0 ? -db2 : db2); i++) g = g * (db2 < 0 ? dn : up) >> 16;
    return (int32_t)g;
}
/* Q15 gain at sample s of a fade over [a, b): shape 0 in, 1 out, 2 both; curve 0 linear, 1 power (slow start),
 * 2 log (fast start); pct: the fade's length in % of the range (both: of each half) */
int32_t te_fade_gain(int32_t s, int32_t a, int32_t b, int shape, int curve, int pct)
{
    int32_t L = (int32_t)((int64_t)(b - a) * pct / 100), g = 32767;
    if (shape == 2) L /= 2;
    if (L < 1) L = 1;
    if (shape != 1) { int32_t d = s - a; if (d < L) g = (int32_t)((int64_t)d * 32767 / L); }    /* in, both */
    if (shape != 0) { int32_t d = b - 1 - s; if (d < L) { int32_t h = (int32_t)((int64_t)d * 32767 / L); if (h < g) g = h; } }
    if (g < 0) g = 0;
    if (curve == 1) g = g * g >> 15;                               /* power */
    else if (curve == 2 && g) { const int32_t h = 32767 - g; g = 32767 - (h * h >> 15); }   /* log (0 stays 0) */
    return g;
}
static int32_t fade_g(int32_t s) { return te_fade_gain(s, te.ja, te.jb, te.jfade, te.jcurve, te.jparam); }
static int rev_step(void)                                          /* in place: the two ends swapped and reversed, inwards */
{
    const int32_t a = te.ja, b = te.jb, half = (b - a) / 2, off = te.jpos - a;
    const int32_t n = half - off < TE_STEP ? half - off : TE_STEP;
    if (n <= 0) return 0;
    const int32_t f = a + off, e = b - off - n;                    /* the front block, the back block (same size) */
    if (!te_io_read(te.t, f, te.buf, n) || !te_io_read(te.t, e, te.ubuf, n)) { te.msg = "read failed"; return 0; }
    for (int32_t i = 0; i < n / 2; i++) { int16_t x = te.buf[i]; te.buf[i] = te.buf[n - 1 - i]; te.buf[n - 1 - i] = x; }
    for (int32_t i = 0; i < n / 2; i++) { int16_t x = te.ubuf[i]; te.ubuf[i] = te.ubuf[n - 1 - i]; te.ubuf[n - 1 - i] = x; }
    if (!te_io_write(te.t, f, te.ubuf, n) || !te_io_write(te.t, e, te.buf, n)) { te.msg = "write failed"; return 0; }
    te.jpos += n;
    return te.jpos - a < half;
}
static int job_step(void)                                          /* one step of the job: 1 = more to do */
{
    const int32_t a = te.ja, b = te.jb;
    if (te.job == TE_J_REV) return rev_step();
    if (te.job == TE_J_DUP) return dup_step();
    if (te.pass == 1) {                                            /* measuring pass: norm (peak), dc (sum) */
        const int n = b - te.jpos < TE_STEP ? b - te.jpos : TE_STEP;
        if (n <= 0) { te.pass = 2; te.jpos = a; return 1; }
        if(!te_io_read(te.t,te.jpos,te.buf,n)){te.msg="read failed";return 0;}
        for (int i = 0; i < n; i++) { int v = te.buf[i]; te.jacc += v; if (v < 0) v = -v; if (v > te.jpeak) te.jpeak = v; }
        te.jpos += n;
        return 1;
    }
    /* writing pass: whole peak buckets read, the range inside transformed and written */
    const int32_t base = te.a0 + (te.jpos - te.a0) / TE_PK * TE_PK;
    if (base >= b) return 0;
    int32_t end = base + TE_STEP; if (end > te.a1) end = te.a1;
    const int n = end - base;
    if(!te_io_read(te.t,base,te.buf,n)){te.msg="read failed";return 0;}
    const int32_t lo = a > base ? a : base, hi = b < end ? b : end;
    const int32_t norm = te.jpeak ? (int32_t)(((int64_t)32767 << 16) / te.jpeak) : 65536;
    const int32_t gq = gain_q16(te.gain_db2), mean = (int32_t)(te.jacc / (b - a));
    for (int32_t s = lo; s < hi; s++) {
        int16_t *p = &te.buf[s - base]; int32_t v = *p;
        switch (te.job) {
        case TE_J_ZERO: v = 0; break;
        case TE_J_GAIN: v = (int32_t)((int64_t)v * gq >> 16); if (te.jinv) v = -v; break;   /* (-32768 inverts to 32767) */
        case TE_J_NORM: v = (int32_t)((int64_t)v * norm >> 16); break;
        case TE_J_FADE: v = v * fade_g(s) >> 15; break;
        case TE_J_DC:   v -= mean; break;
        }
        *p = sat(v);
    }
    if(hi>lo&&!te_io_write(te.t,lo,te.buf+(lo-base),hi-lo)){te.msg="write failed";return 0;}
    peaks_of(base, te.buf, n);
    for (int i = 0; i < TE_RB; i++) if (te.rb_at[i] >= base - TE_STEP && te.rb_at[i] < end) te.rb_at[i] = -1;   /* reread */
    te.jpos = end;
    return end < b;
}

/* ---- playback blocks (main loop fills, audio reads) ---- */
static int16_t *rb_find(int32_t blk) { for (int i = 0; i < TE_RB; i++) if (te.rb_at[i] == blk) return te.rb + i * TE_STEP; return 0; }
static void rb_fill(void)
{
    if (te.t < 0) return;
    const int32_t h = te.head & ~(TE_STEP - 1);
    const int32_t edge=te.t==4 && te.last==2?te.s1-1:te.s0;
    const int32_t want[4] = { h, h + TE_STEP, h - TE_STEP,edge&~(TE_STEP-1) };
    int count=te.t==4?4:3;
    static uint32_t tick; tick++;
    for (int w = 0; w < count; w++) {
        const int32_t blk = want[w];
        if (blk < (te.a0 & ~(TE_STEP - 1)) || blk >= te.a1) continue;
        int k = -1;
        for (int i = 0; i < TE_RB; i++) if (te.rb_at[i] == blk) { k = i; break; }
        if (k >= 0) { te.rb_used[k] = tick; continue; }
        uint32_t age = 0; k = 0;                                   /* the least recently wanted buffer */
        for (int i = 0; i < TE_RB; i++) {
            int keep = 0; for (int x = 0; x < count; x++) if (te.rb_at[i] == want[x]) keep = 1;
            if (!keep && tick - te.rb_used[i] >= age) { age = tick - te.rb_used[i]; k = i; }
        }
        te.rb_at[k] = -1;
        te_io_read(te.t, blk, te.rb + k * TE_STEP, TE_STEP);
        for (int i = 0; i < TE_STEP; i++) if (!te_covered(blk + i)) te.rb[k * TE_STEP + i] = 0;   /* cut gaps play silent */
        te.rb_used[k] = tick; te.rb_at[k] = blk;
        return;                                                    /* one block per pass */
    }
}
static int16_t rd(int32_t s)
{
    if (s < te.a0 || s >= te.a1) return 0;
    const int32_t blk = s & ~(TE_STEP - 1);
    if (!rd_p || blk != rd_blk || (rd_p && te.rb_at[(rd_p - te.rb) / TE_STEP] != blk)) { rd_p = rb_find(blk); rd_blk = blk; }
    return rd_p ? rd_p[s & (TE_STEP - 1)] : 0;
}
void te_block(int16_t *l, int16_t *r)                              /* audio */
{
    if (te.t < 0) return;
    int32_t a, b; te_sel_range(&a, &b);
    if (te.play == 1) {
        /* fade mode: heard through the fade (gain at the block's two ends, linear between: no division per sample) */
        const int fade = te.mode == TE_M_FADE;
        int32_t g0 = 32767, g1 = 32767;
        if (fade) {
            const int32_t h0 = te.head, h1 = te.head + 64;
            g0 = h0 >= a && h0 < b ? te_fade_gain(h0, a, b, te.fd_shape, te.fd_curve, te.fd_pct) : 32767;
            g1 = h1 >= a && h1 < b ? te_fade_gain(h1, a, b, te.fd_shape, te.fd_curve, te.fd_pct) : g0;
        }
        for (int i = 0; i < 64; i++) {
            if (te.head >= b || te.head >= te.a1) { te.play = 0; te.head = te.play_from; for (; i < 64; i++) l[i] = r[i] = 0; return; }
            int32_t v = rd(te.head++);
            if (fade) v = v * (g0 + ((g1 - g0) * i >> 6)) >> 15;
            l[i] = r[i] = (int16_t)v;
        }
        return;
    }
    if (te.scrub) {                                                /* tape-like: the head moves at the scrub speed, slowing down */
        for (int i = 0; i < 64; i++) {
            const int32_t s0 = rd(te.head), s1 = rd(te.head + 1);
            l[i] = r[i] = (int16_t)(s0 + ((s1 - s0) * (int32_t)(te.hfrac >> 1) >> 15));
            int64_t p = ((int64_t)te.head << 16) + te.hfrac + te.scrub;
            if (p < (int64_t)te.a0 << 16) p = (int64_t)te.a0 << 16;
            if (p > (int64_t)(te.a1 - 2) << 16) p = (int64_t)(te.a1 - 2) << 16;
            te.head = (int32_t)(p >> 16); te.hfrac = (uint32_t)p & 0xFFFF;
        }
        te.scrub = te.scrub * 15 / 16;
        if (te.scrub > -2048 && te.scrub < 2048) te.scrub = 0;
    }
}

/* ---- controls ---- */
void te_play_key(void)
{
    if (te.play == 1) { te.play = 2; return; }
    if (te.play == 0) { int32_t a, b; te_sel_range(&a, &b); if (te.head < a || te.head >= b) te.head = a; te.play_from = te.head; }
    te.scrub = 0; te.play = 1;
}
void te_stop_key(void)                                           /* stop: the head to the blue marker, else the clip start */
{ te.play = 0; te.scrub = 0; te.head = te.play_from = te.s1 > te.s0 ? te.s0 : te.a0; }
void te_rescan(void)                                             /* the tape changed under us (an undo, a drop): rows, peaks, blocks again */
{
    if (te.t < 0) return;
    rows_refresh(); te.pk_done = 0; te.non = 0;
    for (int i = 0; i < te.npk; i++) te.pk[i] = te.pk_lo[i]=0;
    for (int i = 0; i < TE_RB; i++) te.rb_at[i] = -1;
    te.job = TE_J_SCAN;
}
void te_marker(int which, int32_t delta)                          /* delta in samples */
{
    if (te.s1 <= te.s0) { te.s0 = te.a0; te.s1 = te.a1; }          /* first move: the selection starts as the whole clip */
    if (which == 0) te.s0 = clampi(te.s0 + delta, te.a0, te.s1 - 1);
    else te.s1 = clampi(te.s1 + delta, te.s0 + 1, te.a1);
    te.last = (uint8_t)which;
}
void te_zoom(int steps)                                            /* around the last moved marker (or the head) */
{
    const int32_t len = te.a1 - te.a0;
    const int32_t c = te.s1 > te.s0 ? (te.last ? te.s1 : te.s0) : te.head;
    int64_t v = te.vlen;
    for (int i = 0; i < (steps < 0 ? -steps : steps); i++) v = steps > 0 ? v * 3 / 4 : v * 4 / 3;
    te.vlen = (int32_t)(v > len ? len : v < 300 ? (len<300?len:300) : v);
    te.manual_max=(te.vlen<=300);
    te.v0 = clampi(c - te.vlen / 2, te.a0, te.a1 - te.vlen);
}
void te_scrub_turn(int32_t delta)                                  /* red: scrub speed from the turn */
{
    if (te.play == 1) te.play = 2;
    int64_t v = te.scrub + (int64_t)delta * 48;                    /* a click: about 0.75x */
    te.scrub = (int32_t)(v > 0x80000 ? 0x80000 : v < -0x80000 ? -0x80000 : v);
}

/* ---- main loop ---- */
int te_service(void)
{
    if (te.t < 0) return 0;
    if (te.job == TE_J_SCAN) {
        const int32_t pos = te.a0 + te.pk_done, n = te.a1 - pos < TE_STEP ? te.a1 - pos : TE_STEP;
        if (n <= 0) { onsets(); te.job = TE_J_NONE; return 1; }
        if(!te_io_read(te.t,pos,te.buf,n)){te.msg="read failed";te.job=TE_J_NONE;return 0;}
        for (int i = 0; i < n; i++) if (!te_covered(pos + i)) te.buf[i] = 0;
        peaks_of(pos, te.buf, n);
        te.pk_done += n;
        return 1;
    }
    if (te.job != TE_J_NONE) {
        const int j = te.job;
        if (!job_step()) {
            const int32_t a = te.ja, b = te.jb;
            te.job = TE_J_NONE;
            te_edit(0, te.t, a, b);
            static const char *const nm[] = { "", "", "zero", "gain", "norm", "fade", "rev", "dc", "dup" };
            if (!te.msg) te.msg = j == TE_J_GAIN && te.jinv ? (te.gain_db2 ? "gain inv" : "invert") : nm[j];
            if (j == TE_J_REV) te_rescan(); else onsets();   /* (reverse moves every peak) */
        }
        return 1;
    }
    rb_fill();
    return 0;
}

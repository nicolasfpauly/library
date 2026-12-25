/* Tape clip editor core (te.c): see there. Copyright (C) 2026 pcppcp (op1r-src tape/te.h); kennel changes Copyright (C)
 * 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission. */
#ifndef TE_H
#define TE_H
#include <stdint.h>

#define TE_PK      256                       /* samples per peak entry */
#define TE_MAXLEN  (0xF23FA0)                /* a whole track (R246's kTape_length) */
#define TE_MAXON   1024                      /* detected peaks (< / >) */
#define TE_STEP    0x4000                    /* samples per job step (main loop) */
#define TE_RB      4                         /* playback buffers of TE_STEP samples */

enum { TE_J_NONE, TE_J_SCAN, TE_J_ZERO, TE_J_GAIN, TE_J_NORM, TE_J_FADE, TE_J_REV, TE_J_DC, TE_J_DUP };
enum { TE_M_EDIT, TE_M_FADE, TE_M_GAIN, TE_M_DUP };
#define TE_DUP_FILL 17                       /* dup count past x16: fill to the clip end */
#define TE_DUP_X    64                       /* seam crossfade (samples, at most a quarter of the selection) */    /* tool modes (key labels) */

typedef struct { int32_t a, b; } te_span;

typedef struct {
    int8_t t;                                /* track; < 0: closed */
    int32_t a0, a1;                          /* the window: the clip as opened (stays: cut leaves gaps in it) */
    int32_t s0, s1;                          /* selection (absolute samples) */
    int32_t head, play_from;                 /* play / scrub head */
    uint8_t last;                            /* last moved marker: 0 start, 1 end */
    int32_t v0, vlen;                        /* view */
    uint8_t manual_max;
    volatile uint8_t play;                   /* 0 stopped, 1 playing, 2 paused */
    volatile int32_t scrub;                  /* scrub speed Q16 (decays) */
    uint32_t hfrac;                          /* head fraction Q16 */
    int16_t *pk, *pk_lo; int32_t npk; volatile int32_t pk_done;   /* peaks: max |x| per TE_PK samples from a0; samples scanned */
    int32_t on[TE_MAXON]; int32_t non;       /* detected peaks (absolute) */
    uint8_t job, pass, jfade, jcurve; int32_t ja, jb, jpos, jparam; int64_t jacc; int32_t jpeak;   /* the job (main loop) */
    uint8_t mode, fd_shape, fd_curve, fd_pct; int16_t gain_db2;   /* UI: gain in 0.5 dB */
    uint8_t inv, jinv, dup_n;                /* inv: gain mode inverts too (the job keeps jinv); dup_n: copies 1..16, TE_DUP_FILL */
    const char *msg; uint32_t msg_t;
    int16_t *rb; volatile int32_t rb_at[TE_RB]; uint32_t rb_used[TE_RB];   /* playback buffers */
    int16_t *buf, *ubuf;                     /* work buffers of TE_STEP samples */
} te_state;
static te_state te;

/* platform (tapeedit.c, or the host test) */
static int  te_io_read(int t, int32_t pos, int16_t *d, int n);           /* samples of track t's audio: 1 = ok */
static int  te_io_write(int t, int32_t pos, const int16_t *d, int n);    /* 1 = ok */
static int  te_clips(int t, te_span *out, int max);                        /* track t's clips, sorted by start */
static int  te_clip_add(int t, int32_t a, int32_t b);                       /* 0 = ok */
static int  te_clip_del(int t, int32_t a, int32_t b);
static void te_edit(int before, int t, int32_t a, int32_t b);               /* around a tool's work (a == b: clip rows only) */
static void *te_alloc(unsigned n);                                          /* working memory while open */
static void te_free(void *p);

static int  te_open(int t, int32_t head);           /* 0 ok, else a reason: 1 no clip near the head, 2 no memory */
static void te_close(void);
static int  te_service(void);                       /* main loop: 1 = work done */
static void te_block(int16_t *l, int16_t *r);       /* audio: 64 samples while playing / scrubbing */
static int  te_tool(int job);                       /* start an audio tool on the selection (0 = busy / refused) */
static int  te_trim(void);
static int  te_cut(void);
static int  te_next_peak(int32_t from, int dir);    /* -1: none */
static void te_play_key(void);
static void te_stop_key(void);
static void te_rescan(void);
static void te_marker(int which, int32_t delta);
static void te_zoom(int steps);
static void te_scrub_turn(int32_t delta);
static int  te_busy(void);
static int  te_covered(int32_t s);                  /* s lies in a clip (not a cut gap) */
static int32_t te_fade_gain(int32_t s, int32_t a, int32_t b, int shape, int curve, int pct);   /* Q15 */
static void te_sel_range(int32_t *a, int32_t *b);   /* the selection, or the whole window */
static int32_t te_dup_end(void);                    /* where te.dup_n copies after the selection would end (s1: no room / none) */
#endif

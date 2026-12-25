/* TAPEEDIT, the tape clip editor as a feature file (op1r 81, pcppcp's tape/te.c and te_fw.c; kennel's platform side):
 * hold TAPE and press the scissors on the tape screen. The clip under the selected track's head opens full screen, the
 * tape stops. Keys and screen: te.c's header. Everything is done through kennel's services: the tape file by
 * op1_tape_read / op1_tape_restore, the clip rows by op1_tape_clips_get / _set, every edit reported around its work
 * (op1_tape_tool_edit, so tape undo: TAPE + left keeps it), working memory from heap 0 only while open
 * (op1_heap_alloc / free), the clip's sound through the second output hook (op1_out_post_set2).
 * Copyright (C) 2026 pcppcp (op1r-src); platform side Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1
 * firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")
#include "../../op1_synth.h"
#include "../../op1_feature.h"
#include "../../op1_feature_tape.h"
#define SF_SHARED
#include "../../screens/stroke_font.h"
#ifndef OP1_HOST
#include "../../seq/seq_text.h"
#endif
#include "te.h"
#include "te.c"

#ifndef OP1_HOST
#define KEY_DISPATCH ((void (*)(int, int))0x019B6C74)    /* KeyHandler::dispatch_key: the stock key, no filters */
#define CYCLES() op1_cycles()
#else
#define KEY_DISPATCH(c, p) ((void)(c), (void)(p))
#define CYCLES() host_cycles
static uint32_t host_cycles;
#endif
#define KEY_TAPE 0x04
#define KEY_SHIFT 0x26
#define KEY_SCISSORS 0x0C

/* Loop Tools is a read-only view; only Save Copy creates a file. */
#define EDIT_TRACK 4
static int edit_fd=-1,edit_failed;
static uint8_t hooked;
static int tape_src=-1,tape_base;
static volatile int lift_pending, lift_chord;
static int lift_head,lift_track,lift_bank;
static volatile int direct_edit;
static volatile int edit_phase;
static int32_t edit_len;
static te_span edit_rows[64]; static int edit_n;
static volatile uint8_t edit_request, edit_return;
static op1_tape_clip stage[512]; static int nstage, staging, rows_dirty;
int te_io_read(int t, int32_t pos, int16_t *d, int n) {
    if(t!=EDIT_TRACK)return t>=0&&t<4&&op1_tape_read(t,pos,n,d)==n;
    if((edit_fd<0&&tape_src<0)||pos<0||n<0){edit_failed=1;return 0;}
    int m=pos<edit_len?edit_len-pos:0;if(m>n)m=n;
    if(m){
        int ok=1;
        if(tape_src>=0)ok=op1_tape_read(tape_src,tape_base+pos,m,d)==m;
        else {
            ok=op1_file_seek(edit_fd,pos*2,0)==pos*2;
            for(int done=0;ok&&done<m*2;){
                int got=op1_file_read(edit_fd,(uint8_t*)d+done,m*2-done);
                if(got<=0||got>m*2-done)ok=0;else done+=got;
            }
        }
        if(!ok){edit_failed=1;for(int i=0;i<n;i++)d[i]=0;return 0;}
    }
    for(int i=m;i<n;i++)d[i]=0;
    return 1;
}
int te_io_write(int t, int32_t pos, const int16_t *d, int n) {
    if(t!=EDIT_TRACK)return t>=0&&t<4&&op1_tape_restore(t,pos,n,d)==n;
    edit_failed=1;return 0;
}
int te_clips(int t, te_span *out, int max)
{
    if(t==EDIT_TRACK&&!staging){int n=edit_n<max?edit_n:max;for(int i=0;i<n;i++)out[i]=edit_rows[i];return n;}
    if (!staging) nstage = op1_tape_clips_get(t, stage, 512);
    int n = nstage < max ? nstage : max;
    for (int i = 0; i < n; i++) { out[i].a = stage[i].start; out[i].b = stage[i].stop; }
    return n < 0 ? 0 : n;
}
static void stage_sort(void)
{
    for (int i = 1; i < nstage; i++) for (int k = i; k > 0 && stage[k].start < stage[k - 1].start; k--) { op1_tape_clip x = stage[k]; stage[k] = stage[k - 1]; stage[k - 1] = x; }
}
int te_clip_add(int t, int32_t a, int32_t b)
{
    (void)t;
    if (!staging || b-a < (t==EDIT_TRACK?1:0xDC8) || nstage >= (t==EDIT_TRACK?64:512)) return 1;           /* (R246's shortest clip) */
    stage[nstage].start = a; stage[nstage].stop = b; nstage++; rows_dirty = 1; stage_sort();
    return 0;
}
int te_clip_del(int t, int32_t a, int32_t b)
{
    (void)t;
    for (int i = 0; staging && i < nstage; i++) if (stage[i].start == a && stage[i].stop == b) { stage[i] = stage[--nstage]; rows_dirty = 1; stage_sort(); return 0; }
    return 1;
}
void te_edit(int before, int t, int32_t a, int32_t b)
{
    if(t==EDIT_TRACK){
        if(before){nstage=edit_n;for(int i=0;i<edit_n;i++){stage[i].start=edit_rows[i].a;stage[i].stop=edit_rows[i].b;}staging=1;rows_dirty=0;}
        else{if(rows_dirty){edit_n=nstage;for(int i=0;i<edit_n;i++){edit_rows[i].a=stage[i].start;edit_rows[i].b=stage[i].stop;}}staging=0;rows_dirty=0;}
        return;
    }
    if (before) {
        op1_tape_tool_edit(t, a, b, 1);
        nstage = op1_tape_clips_get(t, stage, 512); if (nstage < 0) nstage = 0;
        staging = 1; rows_dirty = 0;
    } else {
        if (rows_dirty && op1_tape_clips_set(t, stage, nstage) < 0) op1_toast("clips not saved");
        if (rows_dirty) op1_tape_notes_stale(1 << t);
        staging = 0; rows_dirty = 0;
        op1_tape_tool_edit(t, a, b, 0);
    }
}
void *te_alloc(unsigned n) { return op1_heap_alloc(n); }
void te_free(void *p) { op1_heap_free(p); }

static void out_post(int16_t *l, int16_t *r);
static volatile uint8_t shift_held;
#include "loop.c"
#include "pair.h"
#include "inbox.h"
#ifndef OP1_HOST
#define EXCHANGE_OUT
extern int kn_nfp_register(int,void (*)(int,const kn_fat_dev_t*),int (*)(void));
extern int kn_bank_busy(void);
#endif
#include "exchange.h"
#include "reel_disk.h"
#include "storage.h"
#include "detach.h"
#ifdef OP1_HOST
static int disk_active_test;
#define TE_USB_ACTIVE disk_active_test
#else
/* Same read-only flag as beta 24 kennel/kn_tape.c DISK_ACTIVE. */
#define TE_USB_ACTIVE (*(volatile uint8_t *)0xFF906EF9)
#endif
static volatile uint8_t req;

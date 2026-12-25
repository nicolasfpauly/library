#define NFP_LIBRARY 1
/* NFP / OP-1 OG · GPL-3.0-or-later with OP-1 firmware permission.
   Derived from pcppcp (op1r) and Hundekraft TapeEdit. */
#include "../common/base.h"
static volatile uint8_t pend;                           /* main loop: a tool: 1 trim, 2 cut, 0x10 + job */
static uint8_t tape_held, taken[0x40];
static volatile uint8_t save_hold_armed;
static volatile uint32_t stale_at;                      /* tape + left / right (undo) was pressed: look again */
static int32_t acc[4];
#include "../common/record.h"
static int recording_busy(void){return rec.state!=R_IDLE;}

static volatile int returning;
static int local_busy(void){
 return lp.state||lp.request||lp.held||returning||lib.on||lib_direct||lib.job||lib.cmd||lib.dropping||req||opening_list||edit_request||recording_busy()||lib_save_pending;
}
static void back(void){returning=1;}
static void browse(void){if(!local_busy()){lib_prepare_list();req=3;}}
static int ensure_audio(void){
 if(!hooked) hooked=!op1_out_post_set2(out_post);
 return hooked;
}
static const LibraryAPI api={sizeof api,1,local_busy,ensure_audio,back,browse};
static void handoff(void){
 if(!edit_request)return;
 edit_request=0;
 if(!lib.on||lib.job||lib.cmd||lib.dropping||!lib_direct||rec.state)return;
 lib_pv_stop();lib_pv_service();
 if(!editor){restore_browser();op1_toast("no clip editor");return;}
 if(editor->open_file(chosen.path,chosen.len)){lib_direct_close();tape_held=save_hold_armed=0;}
 else restore_browser();
 op1_screen_redraw();
}
static void lib_service(void)
{
    delete_service();
    if(lib.job==LJ_MOVE){rec_move_step();return;}
    navigating=1;
    const int c=lib.cmd;lib.cmd=0;
    const int target=blue_cursor;
    if(lib.on&&lib.page==LP_LIST&&!lib.job&&!lib.dropping&&
       (c==LC_BROWSE||(!c&&target!=lib_source))){
        lib_pv_stop();lib_pv_service();
        browse_scan(target,c==LC_BROWSE&&nav_target==NAV_ENTER&&target==lib_source);
        op1_screen_redraw();
    }
    if (lib.dropping && CYCLES() - lib.drop_t0 > 3200000000u) { lib.dropping=0;op1_toast("drop unconfirmed"); }   /* (8 s: the queue never answered) */
    if(c==LC_RESET&&lib.on&&target==lib_source){
        lib_pv_stop();lib_pv_service();
        if(target&&page_skip){page_skip=0;browse_scan(target,2);}
        lib.sel=0;op1_screen_redraw();
    }
    if(c==LC_DROP)lib_drop_start();
    if (c == LC_LIST || c == LC_LAST) {
        lib_refresh();
        const int last = (int)op1_setting_get(LIB_FEATURE, "cliplib.last", 0);
        int hit = -1; for (int i = 0; i < lib.n; i++) if (lib.e[i].idx == last) hit = i;
        if (c == LC_LAST && hit >= 0) { lib.sel = (uint8_t)hit; lib_load_start(hit); }
        else if (te.t >= 0 || lib_direct) { lib.sel=0; te_stop_key(); lib.page = LP_LIST; lib.pv = 0;
            if(!opening_list)reset_source();
            lib_show_size=0;lib.on=1;opening_list=0;op1_screen_redraw(); }
    } else if (c == LC_LOAD) lib_load_start(lib.sel);
    else if (c == LC_DUP) lib_dup_start();
    else if(c==LC_REN)rename_start();
    else if(c==LC_REN_COMMIT)lib_ren_done(lib_edit_name,1);
    else if (c == LC_CLOSE) { if (lib_direct) lib_direct_close(); else { lib.on = 0; lib.pv = 0; reset_source(); } }
    navigating=0;
    lib_pv_service();
    if (!lib.on && lib.rb_dirty && te.t >= 0 && te.rb) { for (int i = 0; i < TE_RB; i++) te.rb_at[i] = -1; lib.rb_dirty = 0; }
    if (!lib.on && lib.pvfd) { op1_file_close(lib.pvfd - 1); lib.pvfd = 0; }
    if(lib.job==LJ_MOVE)return; /* inline rename was queued in this pass */
    if (!lib.job) return;
    int limit=(lib.job==LJ_SAVE||lib.job==LJ_LIFT)&&te.t==EDIT_TRACK?2048:TE_STEP;
    const int32_t n = lib.len - lib.pos < limit ? lib.len - lib.pos : limit;
    char p[64];
    if(lib.job==LJ_DUP){
        int ok=1;lib_path(p,lib.idx);
        if(lib.fd<0){op1_file_mkdir(LIB_DIR);lib.fd=op1_file_open(p,OP1_FILE_WRITE|OP1_FILE_CREATE|OP1_FILE_TRUNC);if(lib.fd<0)ok=0;}
        if(ok&&n>0){ok=op1_file_read(lib_dup_fd,lib_direct_rb,n*2)==n*2&&op1_file_write(lib.fd,lib_direct_rb,n*2)==n*2;if(ok)lib.pos+=n;}
        if(!ok||lib.pos>=lib.len){
            op1_file_close(lib_dup_fd);lib_dup_fd=-1;
            if(lib.fd>=0){if(op1_file_close(lib.fd)<0)ok=0;lib.fd=-1;}
            if(ok){char key[16];lib_key(key,lib.idx);op1_setting_set_str(LIB_FEATURE,key,lib_nm);mark_added(lib.idx);reset_source();lib_refresh();for(int i=0;i<lib.n;i++)if(lib.e[i].idx==lib.idx)lib.sel=i;}
            else op1_file_unlink(p);
            lib.job=LJ_NONE;op1_toast(ok?"duplicated":"not duplicated");
        }return;
    }
    if (lib.job == LJ_SAVE) {
        int ok = lib_save_valid();
        if (ok && lib.pos == 0 && lib.fd < 0) {
            op1_file_mkdir(LIB_DIR); lib_path(p, lib.idx);
            lib.fd = op1_file_open(p, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
            if (lib.fd < 0) ok = 0;
        }
        if (ok && n > 0) {
            int16_t *buf = lib_direct_rb;
            ok = lib_save_direct && (unsigned)lib_save_track<4 && te_io_read(lib_save_track,lib.sa+lib.pos,buf,n);
            ok=ok&&op1_file_write(lib.fd,buf,(int)n*2)==(int)n*2;
            if (ok) lib.pos += n;
        }
        if (!ok || lib.pos >= lib.len) {
            if (lib.fd >= 0) { if (op1_file_close(lib.fd) < 0) ok = 0; lib.fd = -1; }
            if (!ok) { lib_path(p, lib.idx); op1_file_unlink(p); }
            else { char key[16]; lib_key(key, lib.idx); op1_setting_set_str(LIB_FEATURE, key, lib_nm);
                   op1_setting_set(LIB_FEATURE, "cliplib.last", lib.idx); mark_added(lib.idx);lib_refresh(); }
            lib.job = LJ_NONE; lib_save_reset();
            if(ok){
                /* Initialise the native popup at the terminal frame. No countdown. */
                op1_save_clock_word(0);
                op1_save_clock_show(0,-1,0);
                op1_save_clock_show(0,-1,-2);
            }else op1_toast("not saved");
        }
        return;
    }
    /* load: the file into the clipboard (a one-track lift's content). The content is claimed on the first pass and filled
     * 32 KB a pass; the editor swallows lift / drop meanwhile. */
    if (lib.pos == 0 && lib.fd < 0) {
        lib.fd = read_entry(lib.idx);
        if (lib.fd < 0) { lib.job = LJ_NONE; op1_toast("not loaded"); return; }
        if (op1_clipboard_write(1 << lib.ch, lib.len) < 0 || !(lib.slot = op1_clipboard_slot(lib.ch))) {
            op1_file_close(lib.fd); lib.fd = -1; lib.job = LJ_NONE; op1_toast("clipboard busy, try again"); return;
        }
    }
    int ok = 1;
    if (n > 0) { ok = op1_file_read(lib.fd, lib.slot + lib.pos, (int)n * 2) == (int)n * 2; lib.pos += n; }
    if (!ok || n <= 0) {
        op1_file_close(lib.fd); lib.fd = -1; lib.job = LJ_NONE;
        if (ok && lib.idx<=64) { op1_setting_set(LIB_FEATURE, "cliplib.last", lib.idx); }
        op1_toast(ok ? "lifted" : "not loaded");
    }

}
static int input(const op1_input *in)
{
 if(in->type==OP1_IN_KEY&&in->code==KEY_SHIFT)shift_held=in->pressed;
 if(in->type==OP1_IN_KEY&&in->code==KEY_TAPE&&!in->pressed)tape_held=save_hold_armed=0;
 if(in->type==OP1_IN_KEY&&in->code<64){
    int key=in->code;
    if(key==0x0a&&!in->pressed&&lp.swallow){lp.swallow=0;return 1;}
    if(lp.held&&!in->pressed&&(key==0x0a||key==KEY_SHIFT)){
        lp.held=0;
        if(key==KEY_SHIFT)lp.swallow=1;
        lp.hide=1;
        if(CYCLES()-lp.since>=LP_HOLD)lp.request=LP_SAVE;
        else if(in->mode==2&&!op1_tape_transport()&&!op1_tape_stefan()){
            KEY_DISPATCH(0x0a,1);KEY_DISPATCH(0x0a,0);
        }
        return key==0x0a;
    }
    if(lp.state||lp.request||lp.held){
        if(key==KEY_SHIFT)return 0;
        if(key==0x23&&in->pressed){
            if(lp.held){lp.held=0;lp.swallow=1;lp.hide=1;}
            else lp.cancel=1;
        }
        if(in->pressed)taken[key]=1;
        else if(taken[key])taken[key]=0;
        else return 0;
        return 1;
    }
 }
 if((lp.state||lp.request||lp.held)&&in->type==OP1_IN_KNOB)return 1;
 if(editor&&editor->busy()){
  save_hold_armed=0;
  if(in->type==OP1_IN_KEY&&!in->pressed&&in->code<64&&taken[in->code]){
   taken[in->code]=0;return 1;
  }
  return 0;
 }
    int rr=rec_input(in);if(rr)return rr>0;
    const int open = te.t >= 0;
    const int direct = lib_direct && lib.on;
    if (in->type == OP1_IN_KNOB && ((lib_save_direct && lib.job))) return 1;
    if(in->type==OP1_IN_KNOB&&in->code==0&&opening_list)return lib_knob(0,in->delta);
    if(in->type==OP1_IN_KNOB&&lib.on&&in->code<4)
        return lib_knob(in->code,in->delta);
    if (in->type == OP1_IN_KNOB && tape_held) save_hold_armed = 0;
 if(in->type==OP1_IN_KNOB)return 0;
    if (in->code >= 0x40) return 0;
    const int code = in->code, sh = in->shift || shift_held;
    if(in->type==OP1_IN_KEY&&in->pressed&&!local_busy()&&!open&&in->mode==2&&!tape_held){
        if(code==0x0a)lp.armed=0;
        if((code==0x0a&&sh)||(code==0x0b&&lp.armed&&!sh)){
            if(op1_tape_transport()||op1_tape_stefan()){taken[code]=1;op1_toast("stop tape first");return 1;}
            if(code==0x0a){lp.since=CYCLES();lp.held=1;}
            else {lp.request=LP_CHECK;taken[code]=1;}
            return 1;
        }
        if(code==0x23)lp.armed=0;
    }
    if(!in->pressed&&code==0x3E&&red_down){red_release();taken[code]=0;return 1;}
    if(in->pressed)delete_stop();
    if(lib.on&&lib.page==LP_RENAME&&in->pressed&&code!=KEY_SHIFT&&
       (code<0x3B||code>0x3E)&&!lib.cmd)rename_cancel();
    if (code != KEY_TAPE && in->pressed) save_hold_armed = 0;
    if (lib_save_direct && (lib.job || lib_save_pending) && in->pressed && code != KEY_TAPE) {
        taken[code] = 1; return 1;
    }
    if (code == KEY_TAPE) {
        if (in->pressed && lib_save_direct && lib.job) { taken[code]=1; return 1; }
        if (!in->pressed) {save_hold_armed = 0;tape_held=0;}
        if (in->pressed) save_hold_armed = !sh && !open && !direct && in->mode == 2 &&
            !lib.job && !lib_save_pending && op1_tape_transport() == OP1_TAPE_STOPPED && !op1_tape_stefan();
        if (in->pressed && in->mode == 2 && (sh || direct)) {
            taken[code] = 1;
            if (lib.job || lib.dropping || pend || te_busy()) { op1_toast("busy"); return 1; }
            if (direct) lib_open_req(LC_CLOSE);
            else if (open) {lib_prepare_list();lib_open_req(LC_LIST);}
            else if (op1_tape_transport() != OP1_TAPE_STOPPED || op1_tape_stefan()) op1_toast("stop tape first");
            else {lib_prepare_list();req = 3;}
            return 1;
        }
        if (!in->pressed && taken[code]) { taken[code] = 0; return 1; }
        tape_held = in->pressed; return 0;
    }
    if (code == KEY_SHIFT) { shift_held = in->pressed; return 0; }
    if (!open && !in->pressed && taken[code]) { taken[code] = 0; return 1; }
    if (lib.on) {
        if (in->pressed && code >= 0x02 && code <= 0x05) {
            if (lib.job || lib.dropping) { taken[code] = 1; return 1; }
            lib_open_req(LC_CLOSE); return 0;
        }
        if (!in->pressed && taken[code]) { taken[code] = 0; return 1; }
        /* Scissors enters the tape editor, without cutting the tape. */
        if(in->pressed&&code==KEY_SCISSORS&&(lib_source==SRC_LOOPS||blue_cursor==SRC_LOOPS||lib_source==SRC_TAPES||blue_cursor==SRC_TAPES)){taken[code]=1;return 1;}
        if(in->pressed && code==KEY_SCISSORS && !lib.job && !lib.dropping && lib.page==LP_LIST){
            if(!edit_request&&select_edit()){lib_pv_stop();edit_request=1;}taken[code]=1;return 1;
        }
        const int handled = lib_input(code, in->pressed, sh);
        if (handled && in->pressed) taken[code] = 1;
        return handled;
    }
 return 0;
}
static void service(void)
{
    if(lp.hide){lp.hide=0;op1_save_clock_show(0,-1,-1);op1_save_clock_word(0);}
    if(lp.held||lp.state||lp.request){lp_service();return;}
    if(rec.state)rec_service();
 if(returning){returning=0;restore_browser();op1_screen_redraw();return;}
    if (req == 3) {
        req = 0;
        if (op1_tape_transport() != OP1_TAPE_STOPPED || op1_tape_stefan()) op1_toast("stop tape first");
        else {
            if (!hooked) hooked = ensure_audio();
            if (!hooked) op1_toast("preview unavailable");
            else { lib_direct = 1; lib_open_req(LC_LIST); }
        }
    }
    lib_service();
    if(opening_list&&!lib.on&&!req)opening_list=0;
 handoff();
}
static void event(int id, int32_t arg)
{

 if(id==OP1_EV_DISK||id==OP1_EV_TAPE_SWITCH||(id==OP1_EV_MODE&&arg!=2)||
    (id==OP1_EV_TRANSPORT&&op1_tape_transport()!=OP1_TAPE_STOPPED)){
    if(lp.held){lp.held=0;lp.swallow=1;lp.hide=1;}
    if(lp.state||lp.request)lp.cancel=1;
    lp.armed=0;
 }
 if(id==OP1_EV_TAPE_EDIT&&lp.state&&OP1_TAPE_EDIT_OP(arg)!=OP1_TAPE_TOOL)lp.cancel=1;
 if(id==OP1_EV_REGISTER){
  published=op1_link_publish("library.ui",1,&api,sizeof api)==0;
  return;
 }
 if(id==OP1_EV_BOOT_DONE)bind_pair();
    if(id==OP1_EV_DISK||id==OP1_EV_TAPE_SWITCH||(id==OP1_EV_MODE&&arg!=2)||
       (id==OP1_EV_TRANSPORT&&op1_tape_transport()!=OP1_TAPE_STOPPED)){
        returning=0;
        delete_stop();
        if(lib.job==LJ_MOVE)rec_move_finish(0);
        if(lib.page==LP_RENAME||lib.page==LP_GRID)rename_cancel();
        if(lib.cmd==LC_REN||lib.cmd==LC_REN_COMMIT)lib.cmd=0;
    }
    if(rec.state&&(id==OP1_EV_DISK||id==OP1_EV_TAPE_SWITCH||(id==OP1_EV_MODE&&arg!=2)||
       (id==OP1_EV_TRANSPORT&&op1_tape_transport()!=OP1_TAPE_STOPPED))){
        rec.state=R_EXIT;rec.error=4;rec_service();
    }
    if (id == OP1_EV_KEY_HOLD && arg == KEY_TAPE && save_hold_armed && tape_held) {
        save_hold_armed = 0;
        lib_save_prompt_range(1);
    }

    if (id == OP1_EV_SERVICE) {service();}
    if (id == OP1_EV_TRANSPORT && op1_tape_transport() != OP1_TAPE_STOPPED) { save_hold_armed = 0; lib_save_abort_direct(); }
    if (id == OP1_EV_TRANSPORT && lib_direct && op1_tape_transport() != OP1_TAPE_STOPPED) { lib_pv_stop(); if (!lib.job) lib_direct_close(); }
    if (id == OP1_EV_TAPE_EDIT) lib_edit(OP1_TAPE_EDIT_OP(arg) == OP1_TAPE_DROP, OP1_TAPE_EDIT_BEFORE(arg));
    if (id == OP1_EV_TAPE_DRAINED) lib_drained();
    if ((id == OP1_EV_MODE && arg != 2) || id == OP1_EV_TAPE_SWITCH || id == OP1_EV_DISK) { edit_request=0;save_hold_armed = 0; lib_save_abort_direct(); opening_list=0;if (req == 3) req = 0; if (lib_direct) lib_direct_close(); }
    (void)arg;
}
/* ---- screen (Gfx thread): a black cover over the tape screen, then the clip ---- */
static const uint8_t c_bg[4] = { 0x01, 0x01, 0x01, 255 }, c_white[4] = { 0xFF, 0xFF, 0xFF, 255 },
    c_blue[4] = { 0x4D, 0x9E, 0xFF, 255 }, c_green[4] = { 0x00, 0xED, 0x95, 255 }, c_grey[4] = { 0x6F, 0x71, 0x73, 255 },
    c_red[4] = { 0xFF, 0x3A, 0x5D, 255 }, c_lilac[4] = { 0xAE, 0xB1, 0xDC, 255 };
#define X0 10
#define X1 310
#define COLS (X1 - X0)
#define YT 26
#define YB 104
#define YM 65
static void ln(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, const uint8_t *c) { sf_line(r, x0, y0, x1, y1, w, c); }
static char *put_u(char *p, uint32_t v, int digits) { char d[12]; int n = 0; do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v || n < digits); while (n) *p++ = d[--n]; *p = 0; return p; }
static char *put_s(char *p, const char *s) { while (*s) { char c = *s++; *p++ = c >= 'a' && c <= 'z' ? (char)(c - 32) : c; } *p = 0; return p; }
static char *put_time(char *p, int32_t s)                         /* m:ss.cc */
{
    uint32_t cs = (uint32_t)((int64_t)s * 100 / 44100);
    p = put_u(p, cs / 6000, 1); *p++ = ':'; p = put_u(p, cs / 100 % 60, 2); *p++ = '.'; return put_u(p, cs % 100, 2);
}
static void txt(void *r, int x, int y, const char *s, const uint8_t *c) { sf_text(r, x << 10, y << 10, 0x600, s, 0x300, c); }
static int32_t xq(int32_t s) {
    if(s<te.v0)return OP1_Q10(X0-1);
    if(s>te.v0+te.vlen)return OP1_Q10(X1+1);
    return OP1_Q10(X0)+(int32_t)(((int64_t)(s-te.v0)*COLS*1024)/te.vlen);
}
#include "../common/assets/ear_native.h"
static const uint8_t cl_blue[4] = {0x4d,0x9e,0xff,255}, cl_green[4] = {0x00,0xed,0x95,255},
    cl_sel[4] = {0x00,0x59,0x3a,255}, cl_dimblue[4] = {0x26,0x5e,0x6e,255},
    cl_dimgreen[4] = {0x16,0x6c,0x46,255}, cl_black[4] = {0,0,0,255};
#include "../common/assets/glyphs.h"
/* The overlay uses the documented panel framebuffer mapping (op1_plugin.h).
 * Only this browser uses pixel drawing; the original editor remains untouched.
 * At 320,376,400 panel rows each logical pixel maps to one or two hardware
 * pixels. All coordinates are clamped to the 320 x 160 design. */
#ifdef OP1_HOST
static uint16_t cl_host_frame[400*256];
static int cl_host_rows=320,cl_host_cols=160;
#endif
static uint16_t *cl_fb;
static int cl_rows, cl_cols;
static uint16_t cl_xedge[321],cl_yedge[161];
static uint16_t cl_565(const uint8_t *c) {return (uint16_t)((c[0]>>3)<<11 | (c[1]>>2)<<5 | (c[2]>>3));}
static int cl_init(void *r)
{
#ifdef OP1_HOST
    (void)r;cl_fb=cl_host_frame;cl_rows=cl_host_rows;cl_cols=cl_host_cols;
#else
    const uint32_t *d=r;
    if(!d || !op1_raster_live(d))return 0;
    int rows=op1_panel_rows(d);
    if((rows!=320 && rows!=376 && rows!=400)||d[2]!=512||d[1]<(150*rows+319)/320||d[1]>256||d[3]<rows||!d[0])return 0;
    cl_fb=(uint16_t *)(uintptr_t)d[0];
    cl_rows=rows;cl_cols=(int)d[1];
#endif
    static int old;
    if(old!=cl_rows){
        for(int i=0;i<=320;i++)cl_xedge[i]=(uint16_t)(i*cl_rows/320);
        for(int i=0;i<=160;i++)cl_yedge[i]=(uint16_t)(i*cl_rows/320);
        old=cl_rows;
    }
    return 1;
}
static void cl_rect(void *r,int x,int y,int w,int h,const uint8_t *c)
{
    (void)r;
    if(x<0||y<0||w<1||h<1||x+w>320||y+h>160)return;
    const uint16_t v=cl_565(c);
    for(int px=cl_xedge[x];px<cl_xedge[x+w];px++){
        uint16_t *dst=cl_fb+(cl_rows-1-px)*256;
        for(int py=cl_yedge[y];py<cl_yedge[y+h] && py<cl_cols;py++)dst[py]=v;
    }
}
static void cl_text(void *r,int x,int y,const char *str,int small,int right,int maxw,const uint8_t *fg,const uint8_t *bg)
{
    const cl_glyph *gs=small?cl_small_glyphs:cl_big_glyphs;
    const uint8_t *alpha=small?cl_small_alpha:cl_big_alpha;
    int w=0,n=0;
    for(;str[n] && n<19;n++){unsigned k=(unsigned char)str[n];if(k<32||k>=96)k='?';int a=gs[k-32].advance;if(w+a>maxw)break;w+=a;}
    if(right)x-=w;
    for(int i=0;i<n;i++){
        unsigned k=(unsigned char)str[i];if(k<32||k>=96)k='?';
        const cl_glyph *g=gs+k-32;
        int height=small==2?g->h+2:g->h;
        for(int yy=0;yy<height;yy++)for(int xx=0;xx<g->w;xx++){
            unsigned a=alpha[g->offset+(yy*g->h/height)*g->w+xx];if(!a)continue;
            uint8_t c[4];
            for(int j=0;j<3;j++)c[j]=(uint8_t)((fg[j]*a+bg[j]*(255-a)+127)/255);
            c[3]=255;cl_rect(r,x+xx,y+yy,1,1,c);
        }
        x+=g->advance;
    }
}
/* HK's native text service (the same one used by sbrowse and naming).
 * Separate fixed objects for each label: no per-frame constructors or allocation.
 * Host screenshots use our own existing atlas only, not the firmware font. */
#ifndef OP1_HOST
#define CL_TX_N 100
static uint32_t cl_tx[CL_TX_N][OP1_TEXT_SIZE/4];
static char cl_shown[CL_TX_N][20];
static uint8_t cl_made[CL_TX_N];
static void cl_native(void *r,int id,int x,int y,int sz,int right,const char *text,const uint8_t *fg,const uint8_t *bg,int maxw)
{
    (void)bg;(void)maxw;
    if(!text[0])return;
    if(!cl_made[id]){op1_text_ctor_a(cl_tx[id],OP1_Q10(x),y,sz,fg,right==3?1:right?2:0);cl_made[id]=1;}
    int i=0;while(text[i]&&i<19&&cl_shown[id][i]==text[i])i++;
    if(text[i]!=cl_shown[id][i]){op1_text_set(cl_tx[id],text);for(i=0;i<19&&text[i];i++)cl_shown[id][i]=text[i];cl_shown[id][i]=0;}
    static const int32_t m[9]={1024,0,0,0,1024,0,0,0,1024};op1_text_draw(cl_tx[id],r,m);
}
#else
static void cl_native(void*r,int id,int x,int y,int sz,int right,const char*text,const uint8_t*fg,const uint8_t*bg,int maxw)
{(void)id;(void)sz;if(right==3){int n=0;while(text[n])n++;x-=n*3;right=0;}char upper[40];put_s(upper,text);cl_text(r,x,y,upper,1,right,maxw,fg,bg);}
#endif
// Stock text uses lower-case codes for capitals. Preserve case on disk.
static char label_char(char c){return c>='A'&&c<='Z'?c+32:c;}
static void lib_draw(void *r)
{
    char s[40], *p;
    if (!cl_init(r)) return;
    /* Draws pixels outside the firmware's SVG tree: feed HK's frame-skip hash.
       Include every visible value, including the inline name and cursor. */
    uint32_t h=0x434c0300u;
    h=h*33+rs_menu;h=h*33+rs_choice;h=h*33+rs_writing;h=h*33+snap_pct;h=h*33+snap_check;h=h*33+lib.job;h=h*33+blue_cursor;h=h*33+lib_source;h=h*33+lib.sel;h=h*33+lib.n;h=h*33+lib.page;h=h*33+lib_show_size;
    for(int i=0;i<lib.n&&i<LIB_MAX;i++){h=h*33+(uint32_t)lib.e[i].len;for(int k=0;k<LIB_NAME&&lib.e[i].name[k];k++)h=h*33+(uint8_t)lib.e[i].name[k];}
    if(lib.page==LP_RENAME){h=h*33+lib_ren_cursor;for(int k=0;k<LIB_NAME&&lib_edit_name[k];k++)h=h*33+(uint8_t)lib_edit_name[k];}
    op1_screen_hash(0,h*33+lp.mask);
    cl_rect(r,0,0,320,160,cl_black);
    const uint16_t *ear=cl_rows==400?ear_400:cl_rows==376?ear_376:ear_320;
    const int ew=cl_rows==400?EAR_W_400:cl_rows==376?EAR_W_376:EAR_W_320;
    const int eh=cl_rows==400?EAR_H_400:cl_rows==376?EAR_H_376:EAR_H_320;
    const int ex=cl_xedge[14],ey=cl_yedge[9];
    for(int yy=0;yy<eh&&ey+yy<cl_cols;yy++)for(int xx=0;xx<ew&&ex+xx<cl_rows;xx++)
        cl_fb[(cl_rows-1-ex-xx)*256+ey+yy]=ear[yy*ew+xx];
    static const char *const names[6]={"clips","loops","recording","files","sampler","drum"};
    const int src=blue_cursor;
    int row=lp_row(src);
    cl_rect(r,50,8+22*row,108,19,cl_dimblue);
    for(int i=0;i<6;i++)cl_native(r,i,55,12+22*i,13,0,names[i],cl_blue,i==row?cl_dimblue:cl_black,100);
    cl_rect(r,162,9,1,132,cl_blue);

    if(src!=lib_source)return;
    if(src==SRC_LOOPS){
        for(int t=0;t<4;t++){
            int x=53+t*27,on=lp.mask&(1<<t);
            char digit[2]={'1'+t,0};
            cl_rect(r,x,141,21,16,on?cl_green:c_grey);
            if(!on)cl_rect(r,x+1,142,19,14,cl_black);
            cl_native(r,47+t+4*on,x+7,143,11,0,digit,on?cl_black:c_white,on?cl_green:cl_black,12);
        }
    }
    if(lib.job==LJ_SNAP){
        int pct=snap_pct;
        cl_native(r,46,172,56,13,0,rs_writing?"restoring":snap_check?"checking":"saving",cl_green,cl_black,130);
        cl_rect(r,172,80,127,2,c_grey);
        if(pct>0)cl_rect(r,172,80,pct*127/100,2,c_green);
        return;
    }
    int n=lib.n,sel=lib.sel;
    if(!n){cl_native(r,40,172,12,13,0,src?"empty":"no clips",c_grey,cl_black,110);return;}
    if(sel>=n)sel=n-1;
    int first=sel-2;if(first>n-6)first=n-6;if(first<0)first=0;
    // Adapt the sbrowse.c scroll indicator to six rows.
    if(n>6){
        int y0=8+129*first/n, y1=8+129*(first+6)/n;
        cl_rect(r,311,8,1,129,c_grey);
        cl_rect(r,310,y0,2,y1-y0,c_green);
    }
    for(int k=0;k<6&&first+k<n;k++){
        int i=first+k;const uint8_t*bg=i==sel?cl_sel:cl_black;
        if(i==sel)cl_rect(r,167,8+22*k,138,19,cl_sel);
        char nm[LIB_NAME+1];int j=0;
        int ren=lib.page==LP_RENAME&&i==sel;
        const char*name=ren?lib_edit_name:lib.e[i].name;
        int offset=ren&&lib_ren_cursor>=10?lib_ren_cursor-9:0;
        for(;j<(ren?10:lib_show_size==2?10:lib_show_size==1?11:14)&&name[j+offset];j++)nm[j]=label_char(name[j+offset]);nm[j]=0;
        cl_native(r,6+k,172,12+22*k,13,0,nm,cl_green,bg,ren||!lib_show_size?130:87);
        if(ren){
            int c=lib_ren_cursor-offset;
            cl_rect(r,172+c*7,25+22*k,6,1,c_white);
        }else if(lib_show_size&&lib.e[i].len>0){
            // Composite white at 65% before applying glyph coverage.
            uint8_t info[4]={166,166,166,255};
            for(int channel=0;channel<3;channel++)info[channel]+=(7*bg[channel]+10)/20;
            if(lib_show_size==2){
                uint32_t kb=(src==SRC_TAPES?snap_bytes[i]:src==SRC_LOOPS?sizeof(loop_header)+4+(uint32_t)lib.e[i].len*8:(uint32_t)lib.e[i].len*2)/1000;
                if(kb>=1000){p=put_u(s,kb/1000,1);*p++='.';p=put_u(p,(kb%1000)*10/1000,1);}
                else{p=put_u(s,kb,1);}
                lib_cat(p,kb>=1000?"MB":"KB");
            }else{uint32_t sec=(uint32_t)lib.e[i].len/44100;p=put_u(s,sec/60,1);*p++=':';put_u(p,sec%60,2);}
            cl_text(r,301,12+22*k,s,2,1,46,info,bg);
        }
    }

}
static void draw_frame(void *r, int32_t screen)
{
    if(rec.state){
        if(screen!=rec.screen||!cl_init(r))return;
        unsigned h=rec.head,sec=h/44100;
        char text[20],*p=put_u(text,sec/60,1);*p++=':';put_u(p,sec%60,2);
        op1_screen_hash(0,0x52454300u+(h>>10)*8+rec.state);
        cl_rect(r,0,0,320,160,cl_black);
        cl_native(r,41,12,11,13,0,"recording",cl_blue,cl_black,108);
        cl_native(r,42,308,11,13,1,text,c_white,cl_black,70);
        cl_rect(r,16,80,288,1,c_grey);
        int col=(h>>10)%144;
        for(int j=0;j<144;j++){
            int a=rec.peaks[j]*3/4;
            if(a)cl_rect(r,16+2*j,80-a,1,2*a+1,cl_green);
        }
        cl_rect(r,16+2*col,33,1,95,c_white);
        if(rec.state==R_RUN)cl_native(r,43,12,134,13,0,"rec",c_red,cl_black,80);
        else cl_native(r,44,12,134,13,0,rec.state==R_STOP?"saving":"ready",cl_green,cl_black,80);
        return;
    }

    static int was_lib; if(was_lib && !lib.on)op1_screen_redraw(); was_lib=lib.on;
    if(lib.on&&lib.page==LP_GRID)return;
    if (lib.on) { lib_draw(r);  if(delete_popup)op1_save_clock_word("DELETING"); return; }

}
static void overlay(void*r,int32_t screen){draw_frame(r,screen);}
static void out_post(int16_t *l,int16_t *r){
 if(lib_hooked())lib_block(l,r);
 else if(editor)editor->mix(l,r);
}

static const char *const claims[] = {"key:tape:shift+tape",0};
const op1_feature_t FEATURE_library={.api=OP1_FEATURE_API,.priority=603,.name="library",.event=event,.input=input,.overlay=overlay,.claims=claims};

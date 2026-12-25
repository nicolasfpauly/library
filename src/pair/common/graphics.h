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
#include "assets/ear_native.h"
static const uint8_t cl_blue[4] = {0x4d,0x9e,0xff,255}, cl_green[4] = {0x00,0xed,0x95,255},
    cl_sel[4] = {0x00,0x59,0x3a,255}, cl_dimblue[4] = {0x26,0x5e,0x6e,255},
    cl_dimgreen[4] = {0x16,0x6c,0x46,255}, cl_black[4] = {0,0,0,255};
#include "assets/glyphs.h"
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
// Native-panel coverage, Q4 positions. Values below 16 soften the stroke edges.
static void contour_pixel(int x,int y,const uint8_t *ink,int coverage){
    if((unsigned)x>=(unsigned)cl_rows||(unsigned)y>=(unsigned)cl_cols)return;
    if(coverage<0)coverage=0;
    if(coverage>16)coverage=16;
    uint8_t rgb[4];
    for(int k=0;k<3;k++)rgb[k]=(ink[k]*coverage+8)>>4;
    cl_fb[(cl_rows-1-x)*256+y]=cl_565(rgb);
}
static void contour_ring(int x,int y,const uint8_t *ink){
    int radius=6*cl_rows/20;
    int dot=2*cl_rows/20;
    for(int j=-9;j<=9;j++)for(int i=-9;i<=9;i++){
        int d=(i*i+j*j)*256;
        if(d>(radius+24)*(radius+24))continue;
        int delta=d-radius*radius;
        if(delta<0)delta=-delta;
        int alpha=22-delta/(2*radius);
        int center=8+(dot*dot-d)/(2*dot);
        contour_pixel(x+i,y+j,ink,alpha>center?alpha:center);
    }
}

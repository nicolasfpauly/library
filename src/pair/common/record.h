/* Clip capture. Keys publish requests, audio produces mono blocks.
   Only the main loop owns the file and allocates memory. */
#include "../../op1_input.h"
enum { R_IDLE,R_OPEN,R_READY,R_RUN,R_STOP,R_EXIT };
#define R_CAP 32768u
static struct {
    volatile int state,error,busy;
    volatile unsigned head,tail;
    int screen,fd,hook;
    int16_t *buf;
    char path[120];
    volatile uint8_t peaks[144];
} rec={.fd=-1};
static int rec_audio(const int16_t *in,int source,int jack,uint32_t rate){
    (void)source;(void)jack;
    rec.busy=1;TE_FENCE();
    if(rec.state==R_RUN){
        unsigned h=rec.head;
        if(!in||rate!=44100||h-rec.tail>R_CAP-64){
            rec.error=!in?(h?0:1):rate!=44100?2:3;rec.state=R_STOP;
        }else{
            int peak=0;
            for(int i=0;i<64;i++){
                int v=in[i];rec.buf[(h+i)&(R_CAP-1)]=(int16_t)v;
                if(v<0)v=-v;if(v>peak)peak=v;
            }
            unsigned col=(h>>10)%144;
            if(!(h&1023)||rec.peaks[col]<(peak>>9))rec.peaks[col]=(uint8_t)(peak>>9);
            TE_FENCE();rec.head=h+64;
            if(h+64>=LIB_CB_MAX-63)rec.state=R_STOP;
        }
    }
    TE_FENCE();rec.busy=0;
    return 0;
}
static int rec_file(void){
    int32_t tm[6];op1_clock_tm(tm);
    op1_file_mkdir(RECORD_DIR);
    char *s=lib_cat(rec.path,RECORD_DIR "/");
    for(int k=0;k<6;k++){
        int v=tm[k]%100;
        *s++='0'+v/10;*s++='0'+v%10;
    }
    for(int n=1;n<=64;n++){
        char *end=s;
        if(n>1){*end++='-';end=lib_u(end,n);}
        lib_cat(end,".raw");
        int f=op1_file_open(rec.path,OP1_FILE_READ);
        if(f>=0){op1_file_close(f);continue;}
        f=op1_file_open(rec.path,OP1_FILE_CREATE|OP1_FILE_WRITE);
        if(f<0)return -1;
        if(op1_file_seek(f,0,2)==0)return f;
        op1_file_close(f);return -1;
    }
    return -1;
}
static void rec_service(void){
    if(rec.state==R_OPEN){
        lib_pv_stop();lib_pv_service();
        if(op1_tape_transport()!=OP1_TAPE_STOPPED||!lib_direct||!lib.on||te.t>=0||lib.job||
           lib.dropping||lib.cmd||lib_source!=SRC_RECORD||op1_flash_free()<0x44000){
            rec.state=R_IDLE;op1_toast("check tape / room");return;
        }
        /* Preview is stopped and jobs excluded. Reuse its 64 KiB ring. */
        _Static_assert(sizeof lib_direct_rb >= R_CAP*sizeof(int16_t),"preview ring too small");
        rec.buf=lib_direct_rb;
        if(op1_input_observe_at(rec_audio,OP1_INPUT_READ)){
            rec.buf=0;rec.state=R_IDLE;op1_toast("input slots full");return;
        }
        rec.hook=1;rec.error=0;rec.tail=rec.head=0;
        for(int i=0;i<144;i++)rec.peaks[i]=0;
        rec.state=R_READY;op1_screen_redraw();
    }
    if(rec.state<R_RUN)return;
    if(rec.state!=R_RUN&&rec.hook){
        op1_input_unobserve(rec_audio);rec.hook=0;
    }
    if(rec.state!=R_RUN&&rec.busy)return;
    unsigned h=rec.head,t=rec.tail;
    if(h>t&&rec.error<4){
        unsigned n=h-t,offset=t&(R_CAP-1);
        if(n<2048&&rec.state==R_RUN)return;
        if(n>4096)n=4096;
        if(n>R_CAP-offset)n=R_CAP-offset;
        if(rec.fd<0)rec.fd=rec_file();
        if(rec.fd<0||(!(t&32767u)&&op1_flash_free()<0x44000)||
           op1_file_write(rec.fd,rec.buf+offset,n*2)!=(int)(n*2)){
            rec.error=4;rec.state=R_STOP;return;
        }
        TE_FENCE();rec.tail=t+n;op1_screen_redraw();return;
    }
    if(rec.state==R_RUN||rec.hook||rec.busy||(!rec.error&&rec.head!=rec.tail))return;
    int ok=rec.fd>=0&&rec.tail>0&&!rec.error;
    if(rec.fd>=0){
        if(op1_file_close(rec.fd)<0)ok=0;
        /* Keep already flushed PCM on interrupted long takes. */
        if(!ok&&!rec.tail)op1_file_unlink(rec.path);
        rec.fd=-1;
    }

    rec.buf=0;
    int show=rec.state==R_STOP&&lib.on&&lib_direct&&lib_source==SRC_RECORD;
    if(ok&&show){
        lib_cat(chosen.path,rec.path);lib_cat(chosen.dir,RECORD_DIR);
        chosen.root=blen(RECORD_DIR);chosen.skip=0;chosen.src=SRC_RECORD;
        chosen.info=lib_show_size;chosen.len=rec.tail;
        browse_scan(SRC_RECORD,0);
        edit_request=1;
    }else if(!ok&&show){
        if(rec.tail)browse_scan(SRC_RECORD,0);
        op1_toast(rec.error==3?"input overrun":rec.error==2?"need 44.1k":rec.error==4?"write failed":"no input");
    }
    rec.tail=rec.head=0;rec.state=R_IDLE;op1_screen_redraw();
}
static int rec_input(const op1_input*in){
    int k=in->code;
    if(!rec.state){
        if(in->type!=OP1_IN_KEY||k!=0x3c||!in->pressed||in->shift||shift_held||
           !lib_direct||!lib.on||lib_source!=SRC_RECORD||blue_cursor!=SRC_RECORD||
           navigating||lib.cmd||lib.job||lib.dropping||edit_request||lib.page!=LP_LIST||
           lib.sel>=lib.n||lib.e[lib.sel].len!=-4)return 0;
        rec.screen=in->screen;rec.state=R_OPEN;taken[k]=1;return 1;
    }
    if(in->type==OP1_IN_KNOB)return in->screen==rec.screen?1:-1;
    if(in->type!=OP1_IN_KEY)return -1;
    if(k==KEY_SHIFT){shift_held=in->pressed;return -1;}
    if(k==0x2b)return -1; /* MIC and Shift+MIC belong to the native input controller */
    if(k==0x21||k==0x23||k==KEY_TAPE||k==KEY_SCISSORS||k==0x09||k==0x3c){
        if(k<64)taken[k]=in->pressed;
        if(in->pressed){
            if(k==0x21&&rec.state==R_READY&&in->screen==rec.screen)rec.state=R_RUN;
            if(k==0x23&&rec.state==R_RUN)rec.state=R_STOP;
            if((k==KEY_TAPE||k==KEY_SCISSORS||k==0x09)&&rec.state<=R_READY)rec.state=R_EXIT;
        }
        return 1;
    }
    if(in->screen!=rec.screen)return -1;
    return ((k>=2&&k<=0x0c)||(k>=0x22&&k<=0x25)||(k>=0x2d&&k<=0x2f))?1:-1;
}

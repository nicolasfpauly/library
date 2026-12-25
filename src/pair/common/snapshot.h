/* NFP TapeEdit 1.9.18. Main-loop only. No writes to the active tape.
   Little-endian SNP1: fixed header, mono s16 in track/clip order, CRC32 + DONE.
   Positions are samples, end exclusive. A directory entry alone never commits. */
#include "reel_format.h"
static snap_header shd;
static snap_tail stail;
static uint32_t snap_bytes[LIB_MAX],snap_crc;
static int snap_bank,snap_fd=-1,snap_slot,snap_track,snap_idx,snap_bound,snap_off,snap_pos,snap_new;
static char snap_path[48];
static volatile int snap_abort,snap_pct,snap_check;
static void snap_name(int i){
    rm_path(snap_path,rm_live.id[i]);
}
static int snap_meta(int fd){
    int size=op1_file_seek(fd,0,2);
    if(size<(int)(sizeof shd+sizeof stail)||op1_file_seek(fd,0,0)!=0||
       op1_file_read(fd,&shd,sizeof shd)!=sizeof shd||shd.magic!=SNAP_MAGIC||
       shd.rate!=44100||!shd.frames||shd.frames>4u*0xf23fa0u||shd.end>0xf23fa0u||
       shd.bytes!=sizeof shd+2*shd.frames||size!=shd.bytes+sizeof stail||
       op1_file_seek(fd,shd.bytes,0)!=(int)shd.bytes||op1_file_read(fd,&stail,sizeof stail)!=sizeof stail||
       stail.done!=SNAP_DONE)return 0;
    return 1;
}
static unsigned snap_blocked;
static int snap_index_ok;
static char snap_names[9][LIB_NAME+1];
static void snap_label(int i,const char *value){
    if(rm_live.seq){
        if(value){
            rm_copy(&rm_next,&rm_live,sizeof rm_live);
            lib_cat(rm_next.title[i],value);
            if(!rm_commit()){op1_toast("name write fail");return;}
        }
        lib_cat(snap_names[i],rm_live.title[i]);
        if(!snap_names[i][0]){char*q=lib_cat(snap_names[i],"tape 0");*q++='0'+i;*q=0;}
        return;
    }
    char key[16];lib_u(lib_cat(key,"reel."),i);
    if(value)op1_setting_set_str(LIB_FEATURE,key,value);
    char *b=snap_names[i];b[0]=0;
    if(op1_setting_get_str(LIB_FEATURE,key,b,LIB_NAME+1)<=0||!b[0]){
        char *q=lib_cat(b,"tape 0");*q++='0'+i;*q=0;
    }
    b[10]=0;
}
static void snap_scan(int select){
    lib.n=0;lib.sel=0;page_skip=0;lib_source=SRC_TAPES;
    lib_cat(lib.e[0].name,"+ snapshot");lib.e[0].idx=0;lib.e[0].len=0;
    int n=1;snap_slot=0;snap_blocked=0;
    snap_index_ok=rm_load();
    if(!snap_index_ok){snap_blocked=510;lib.n=1;op1_toast("bank index error");return;}
    unsigned listed=0;
#ifndef OP1_HOST
    static char names[64][16];
    int count=op1_file_list(SNAP_DIR,*names,16,64);
    for(int i=1;i<=8;i++){
        snap_name(i);
        const char*p=snap_path+sizeof SNAP_DIR;
        for(int j=0;j<count;j++){
            int k=0;while(names[j][k]&&names[j][k]==p[k])k++;
            if(!names[j][k]&&!p[k])listed|=1u<<i;
        }
    }
#endif
    for(int i=8;i>0;i--){
        snap_name(i);int fd=op1_file_open(snap_path,OP1_FILE_READ);
        if(fd<0){if(listed&(1u<<i))snap_blocked|=1u<<i;else snap_slot=i;continue;}
        if(snap_meta(fd)&&shd.end&&rx_valid(&shd,shd.bytes+8)){
            snap_label(i,0);lib_cat(lib.e[n].name,snap_names[i]);
            lib.e[n].idx=i;lib.e[n].len=shd.end;snap_bytes[n]=shd.bytes+sizeof stail;
            if(i==select)lib.sel=n;
            n++;
        }else snap_blocked|=1u<<i;
        op1_file_close(fd);
    }
    lib.n=n;
}
static void snap_finish(int ok,const char*msg);
#include "restore.h"
// Main loop supplies the completion state to the REEL overlay.
static int bank_result,bank_partial;
static void snap_finish(int ok,const char*msg){
    if(snap_fd>=0){if(op1_file_close(snap_fd)<0){ok=0;msg="close error";}snap_fd=-1;}
    if(snap_new&&!ok)op1_file_unlink(snap_path);
    if(snap_new&&ok&&lib.on&&lib_source==SRC_TAPES){
        snap_label(snap_slot,"");snap_scan(snap_slot);
    }
    bank_result=ok;bank_partial=rs_writing&&!ok;
    if(rs_writing&&!ok)msg="partial import";
    rs_reset();
    snap_new=0;snap_abort=0;snap_check=0;snap_pct=0;lib.job=LJ_NONE;
#ifdef OP1_HOST
    op1_toast(msg);
#else
    if(ok!=1)op1_toast(msg);
#endif
    op1_screen_redraw();
}
static void snap_begin(void){
    if(!lib_direct||!lib.on||lib_source!=SRC_TAPES||blue_cursor!=SRC_TAPES||lib.job||
       lib.dropping||lib_save_pending||op1_tape_transport()!=OP1_TAPE_STOPPED||op1_tape_stefan()){
        rs_reset();op1_toast("stop tape first");return;
    }
    snap_bank=op1_tape_current();snap_new=0;snap_pct=snap_abort=snap_check=0;
    lib.job=LJ_SNAP;
    if(rs_mode==RS_BLANK){
        // Explicit one-second blank LOAD only. Never fall through from a failed archive read.
        if(lib.sel||!snap_index_ok||rs_slot<1||rs_slot>8||(snap_blocked&(1u<<rs_slot))||
           !rs_read_old()){snap_finish(0,"check tape");return;}
        if(op1_flash_free()<(32u<<20)){snap_finish(0,"low space");return;}
        for(unsigned j=0;j<sizeof shd;j++)((volatile uint8_t*)&shd)[j]=0;
        rs_mode=RS_REPLACE;rs_base=rs_marks=0;rs_clear=1;
        rs_total=rs_old_size;rs_progress=rs_cursor=rs_channel=rs_part=0;
        rs_writing=1;op1_screen_redraw();return;
    }
    if(lib.sel){
        snap_name(lib.e[lib.sel].idx);snap_fd=op1_file_open(snap_path,OP1_FILE_READ);
        if(snap_fd<0||!snap_meta(snap_fd)||op1_file_seek(snap_fd,0,0)!=0){snap_finish(0,"bad snapshot");return;}
        snap_pos=0;snap_crc=~0u;snap_check=1;op1_screen_redraw();return;
    }
    if(!snap_slot){snap_finish(0,"tapes full");return;}
    for(unsigned i=0;i<sizeof shd;i++)((volatile uint8_t*)&shd)[i]=0;
    shd.magic=SNAP_MAGIC;shd.rate=44100;shd.bpm10=op1_tape_bpm10();
    op1_tape_loop_get(&shd.loop,&shd.lo,&shd.hi);
    shd.marks=tm_n;
    if(shd.marks<0||shd.marks>32){snap_finish(0,"marker error");return;}
    for(int i=0;i<shd.marks;i++)shd.mark[i]=tm_pos[i];
    int n=0;
    for(int t=0;t<4;t++){
        int k=op1_tape_clips_get(t,shd.clip+n,512-n);
        if(k<0||k>512-n){snap_finish(0,"clip limit");return;}
        shd.count[t]=k;int last=0;
        for(int i=0;i<k;i++){
            const op1_tape_clip *c=&shd.clip[n++];
            if(c->start<last||c->stop<=c->start||c->stop>0xf23fa0){snap_finish(0,"invalid clips");return;}
            last=c->stop;shd.frames+=c->stop-c->start;if(c->stop>(int)shd.end)shd.end=c->stop;
        }
    }
    if(!n){snap_finish(0,"empty tape");return;}
    shd.bytes=sizeof shd+2*shd.frames;
    if(op1_flash_free()<shd.bytes+sizeof stail+SNAP_KEEP){snap_finish(0,"low space");return;}
    op1_file_mkdir(SNAP_DIR);snap_name(snap_slot);
    snap_fd=op1_file_open(snap_path,OP1_FILE_RDWR|OP1_FILE_CREATE);
    if(snap_fd<0){snap_finish(0,"create failed");return;}
    int end=op1_file_seek(snap_fd,0,2);
    if(end!=0){snap_finish(0,end<0?"seek failed":"slot occupied");return;}
    snap_new=1;
    if(op1_file_write(snap_fd,&shd,sizeof shd)!=sizeof shd){snap_finish(0,"header error");return;}
    snap_track=snap_idx=snap_off=0;snap_bound=shd.count[0];snap_pos=sizeof shd;
    snap_crc=snap_sum(~0u,&shd,sizeof shd);op1_screen_redraw();
}
static void snap_step(void){
    if(snap_abort||!lib.on||lib_source!=SRC_TAPES||op1_tape_current()!=snap_bank||
       op1_tape_transport()!=OP1_TAPE_STOPPED||op1_tape_stefan()){snap_finish(0,"cancelled");return;}
    if(rs_writing){rs_step();return;}
    int left=(int)shd.bytes-snap_pos;
    if(left<0){snap_finish(0,"size error");return;}
    if(snap_check){
        if(!left){
            if(~snap_crc!=stail.crc){snap_finish(0,"verify failed");return;}
            if(rs_mode&&!snap_new){rs_verified();return;}
            if(snap_new&&op1_file_write(snap_fd,&stail,sizeof stail)!=sizeof stail){snap_finish(0,"commit failed");return;}
            snap_finish(1,snap_new?"snapshot saved":"snapshot ok");return;
        }
        int bytes=left>16384?16384:left;
        if(op1_file_read(snap_fd,lib_direct_rb,bytes)!=bytes){snap_finish(0,"read failed");return;}
        snap_crc=snap_sum(snap_crc,lib_direct_rb,bytes);snap_pos+=bytes;
    }else if(!left){
        stail.crc=~snap_crc;stail.done=SNAP_DONE;
        int fd=snap_fd;snap_fd=-1;
        if(op1_file_close(fd)<0||(snap_fd=op1_file_open(snap_path,OP1_FILE_RDWR))<0||
           op1_file_seek(snap_fd,0,2)!=(int)shd.bytes||op1_file_seek(snap_fd,0,0)!=0){
            snap_finish(0,"reopen failed");return;}
        snap_check=1;snap_crc=~0u;snap_pos=0;op1_screen_redraw();
    }else{
        while(snap_idx>=snap_bound){
            if(++snap_track>=4){snap_finish(0,"index error");return;}
            snap_bound+=shd.count[snap_track];
        }
        const op1_tape_clip *c=&shd.clip[snap_idx];int at=c->start+snap_off,n=c->stop-at;
        if(n>8192)n=8192;
        if(op1_tape_read(snap_track,at,n,lib_direct_rb)!=n){snap_finish(0,"tape busy");return;}
        if(op1_file_write(snap_fd,lib_direct_rb,n*2)!=n*2){snap_finish(0,"write failed");return;}
        snap_crc=snap_sum(snap_crc,lib_direct_rb,n*2);snap_pos+=n*2;snap_off+=n;
        if(at+n==c->stop){snap_idx++;snap_off=0;}
    }
    int pct=snap_pos/(shd.bytes/100+1);
    if(pct!=snap_pct){snap_pct=pct;op1_screen_redraw();}
}

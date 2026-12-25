/* Library 0.3.0, OP-1 R246 / HK beta 25. GPL-3.0-or-later with OP-1 permission.
 * Four planar lanes per block. Audio consumes only published RAM blocks.
 * All file and tape operations run in SERVICE. No native clipboard mutation. */
#define LP_ROOT "/yaffs2/user/loops"
#define LP_END 0xf23fa0
#define LP_BLOCK 4096
#define LP_HOLD 320000000u
enum { LP_IDLE, LP_SAVE, LP_CHECK, LP_WRITE };
typedef struct {
    uint32_t magic;
    int32_t len,bpm,counts[4];
    char label[16];
    op1_tape_clip rows[512];
} loop_header;
static loop_header lh;
static struct {
    volatile int state,held,cancel,request,mask,armed,swallow,hide;
    uint32_t since,crc;
    int fd,base,bank,pos,slot,channels,started,written,committed;
    int oldn[4],offset[4];
    op1_tape_clip old[512];
    char path[48];
} lp={.mask=15,.fd=-1};
static int lp_min(void){
#ifdef OP1_HOST
    return 32;
#else
    return *(volatile int32_t*)0x01AA7360; /* same R246 value as kn_clips.c */
#endif
}
static int lp_row(int source){return source==SRC_LOOPS?1:source?source+1:0;}
static int lp_source(int row){return row==1?SRC_LOOPS:row?row-1:0;}
static void lp_path(char *p,int id){lib_cat(lib_u(lib_cat(p,LP_ROOT "/"),id),".loop");}
static void lp_key(char *k,int id){lib_u(lib_cat(k,"loop."),id);}
static int lp_count(int pos){return lh.len-pos<LP_BLOCK?lh.len-pos:LP_BLOCK;}
static int lp_read(int fd,void *out,int size){
    int done=0;
    while(done<size){
        int n=op1_file_read(fd,(uint8_t*)out+done,size-done);
        if(n<=0||n>size-done)return 0;
        done+=n;
    }
    return 1;
}
static int lp_header(int fd){
    if(!lp_read(fd,&lh,sizeof lh)||lh.magic!=0x31504f4cu||lh.len<1||
       lh.len>LP_END||!lh.label[0]||lh.label[14]||
       op1_file_seek(fd,0,2)!=(int)sizeof lh+lh.len*8+4||
       op1_file_seek(fd,sizeof lh,0)!=(int)sizeof lh)return 0;
    int k=0;
    for(int t=0;t<4;t++){
        int last=0;
        if(lh.counts[t]<0||lh.counts[t]>512-k)return 0;
        for(int i=0;i<lh.counts[t];i++){
            op1_tape_clip *c=lh.rows+k++;
            if(c->start<last||c->stop<=c->start||c->stop>lh.len)return 0;
            last=c->stop;
        }
    }
    return k>0;
}
static void lp_scan(void){
    char path[48],key[16];
    lib.n=0;lib.sel=0;page_skip=0;lib_source=SRC_LOOPS;lp.mask=15;
    for(int id=1;id<=LIB_MAX;id++){
        lp_path(path,id);
        int fd=op1_file_open(path,OP1_FILE_READ);
        if(fd<0)continue;
        int valid=lp_header(fd);
        op1_file_close(fd);
        if(!valid)continue;
        int i=lib.n;
        lib.e[i].idx=id;lib.e[i].len=lh.len;
        lp_key(key,id);
        if(op1_setting_get_str(LIB_FEATURE,key,lib.e[i].name,LIB_NAME+1)<=0)
            lib_cat(lib.e[i].name,lh.label);
        lib.e[i].name[LIB_NAME]=0;lib.n=i+1;
    }
}
static int lp_remove(int id){
    char path[48],key[16];lp_path(path,id);lp_key(key,id);
    if(op1_file_unlink(path)<0)return 0;
    if(lp.armed==id)lp.armed=0;
    op1_setting_set_str(LIB_FEATURE,key,"");lp_scan();op1_screen_redraw();return 1;
}
static void lp_preview(void){
    if(lib.pv_new){
        if(lib.pvfd)op1_file_close(lib.pvfd-1);
        lib.pvfd=0;lib.pv_new=0;
        char path[48];lp_path(path,lib.pv_idx);
        int f=op1_file_open(path,OP1_FILE_READ);
        if(f<0||!lp_header(f)||lh.len!=lib.pv_len){
            if(f>=0)op1_file_close(f);
            lib.pv=0;op1_toast("bad loop");return;
        }
        lib.pvfd=f+1;
    }
    if(!lib.pvfd)return;
    int cur=lib.pv_pos/LP_BLOCK;
    for(int w=0;w<2;w++){
        int block=cur+w;
        if(block*LP_BLOCK>=lh.len)block=0;
        if(lib.pv_blk[0]==block||lib.pv_blk[1]==block)continue;
        int k=lib.pv_blk[0]==cur?1:0;
        int pos=block*LP_BLOCK,off=sizeof lh+8*pos;
        lib.pv_blk[k]=-1;
        if(op1_file_seek(lib.pvfd-1,off,0)!=off||
           !lp_read(lib.pvfd-1,lib_direct_rb+k*TE_STEP,lp_count(pos)*8)){
            lib.pv=0;op1_toast("read failed");return;
        }
        if(!lib.pv_new&&lib.pv)lib.pv_blk[k]=block;
    }
}
static void lp_mix(int16_t*l,int16_t*r){
    int mask=lp.mask;
    for(int i=0;i<64;i++){
        int pos=lib.pv_pos,block=pos/LP_BLOCK,start=block*LP_BLOCK;
        int k=lib.pv_blk[0]==block?0:lib.pv_blk[1]==block?1:-1;
        if(k<0||lib.pv_new||!lib.pv){l[i]=r[i]=0;continue;}
        int stride=lib.pv_len-start;if(stride>LP_BLOCK)stride=LP_BLOCK;
        int sum=0;
        for(int t=0;t<4;t++)if(mask&(1<<t))sum+=lib_direct_rb[k*TE_STEP+t*stride+pos-start];
        l[i]=r[i]=sum/4;
        lib.pv_pos=pos+1==lib.pv_len?0:pos+1;
    }
}
static const char *lp_begin_save(void){
    int a=0,b=0;op1_tape_loop_get(0,&a,&b);
    if(a<0||b<=a||b>LP_END)return "set in/out";
    if(op1_flash_free()<(unsigned)(b-a)*8+(4u<<20))return "no room";
    for(unsigned i=0;i<sizeof lh;i++)((volatile uint8_t*)&lh)[i]=0;
    lh.magic=0x31504f4cu;lh.len=b-a;lh.bpm=op1_tape_bpm10();lp.base=a;
    int k=0;
    for(int t=0;t<4;t++){
        int n=op1_tape_clips_get(t,stage,512);
        if(n<0||n>512)return "tape busy";
        for(int j=0;j<n;j++){
            int lo=stage[j].start<a?a:stage[j].start,hi=stage[j].stop>b?b:stage[j].stop;
            if(hi<=lo)continue;
            if(k>=512)return "clip limit";
            if(hi-lo<lp_min())return "short edge clip";
            lh.rows[k].start=lo-a;lh.rows[k++].stop=hi-a;lh.counts[t]++;
        }
    }
    if(!k)return "empty loop";
    int32_t tm[6];op1_clock_tm(tm);
    for(int i=0;i<5;i++){int v=tm[i]%100;lh.label[i*2]='0'+v/10;lh.label[i*2+1]='0'+v%10;}
    op1_file_mkdir(LP_ROOT);
    /* Keep the clock label intact and distinguish same-minute takes. */
    char previous[11];int collision=0;
    for(int id=1;id<=LIB_MAX;id++){
        lp_path(lp.path,id);
        int f=op1_file_open(lp.path,OP1_FILE_READ);
        if(f>=0){
            if(op1_file_seek(f, (int)((char*)lh.label-(char*)&lh),0)>=0&&lp_read(f,previous,10)){
                int j=0;while(j<10&&previous[j]==lh.label[j])j++;
                if(j==10)collision=1;
            }
            op1_file_close(f);continue;
        }
        f=op1_file_open(lp.path,OP1_FILE_WRITE|OP1_FILE_CREATE);
        if(f<0)return "cannot create";
        if(op1_file_seek(f,0,2)!=0){op1_file_close(f);continue;}
        if(collision){lh.label[10]='-';lib_u(lh.label+11,id);}
        lp.slot=id;lp.fd=f;lp.state=LP_SAVE;
        if(op1_file_write(f,&lh,sizeof lh)!=sizeof lh)return "write failed";
        return 0;
    }
    return "loops full";
}
/* Reject collisions before writing. Check the complete payload and silent
 * destination in bounded chunks. Keep the old clip map for error recovery. */
static const char *lp_begin_drop(void){
    lp_path(lp.path,lp.armed);
    lp.fd=op1_file_open(lp.path,OP1_FILE_READ);
    if(lp.fd<0||!lp_header(lp.fd))return "bad loop";
    lp.base=op1_tape_pos_get();
    if(lp.base<0||lp.base>LP_END-lh.len)return "tape too short";
    int old=0,extra=0,k=0;
    for(int t=0;t<4;t++){
        int n=op1_tape_clips_get(t,lp.old+old,512-old);
        if(n<0||n>512-old)return "tape busy";
        lp.offset[t]=old;lp.oldn[t]=n;
        if(lp.channels&(1<<t)){
            if(!lh.counts[t])lp.channels&=~(1<<t);
            else{
                for(int j=0;j<n;j++){
                    op1_tape_clip *c=lp.old+old+j;
                    if(c->start<lp.base+lh.len&&c->stop>lp.base)return "track occupied";
                }
                for(int j=0;j<lh.counts[t];j++)
                    if(lh.rows[k+j].stop-lh.rows[k+j].start<lp_min())return "short edge clip";
                extra+=lh.counts[t];
            }
        }
        old+=n;k+=lh.counts[t];
    }
    if(!extra)return "empty tracks";
    if(old+extra>512)return "clip limit";
    lp.state=LP_CHECK;return 0;
}
static int lp_commit_rows(int t){
    int n=0,j=0,k=0;
    op1_tape_clip *old=lp.old+lp.offset[t];
    for(int i=0;i<t;i++)k+=lh.counts[i];
    while(j<lp.oldn[t]&&old[j].stop<=lp.base)stage[n++]=old[j++];
    for(int i=0;i<lh.counts[t];i++){
        stage[n].start=lp.base+lh.rows[k+i].start;
        stage[n++].stop=lp.base+lh.rows[k+i].stop;
    }
    while(j<lp.oldn[t])stage[n++]=old[j++];
    return op1_tape_clips_set(t,stage,n)==0;
}
static void lp_finish(const char *error){
    int saving=lp.state==LP_SAVE;
    if(lp.fd>=0&&op1_file_close(lp.fd)<0&&!error)error="close failed";
    lp.fd=-1;
    if(saving){
        if(error)op1_file_unlink(lp.path);
        else{char key[16];lp_key(key,lp.slot);op1_setting_set_str(LIB_FEATURE,key,"");}
    }
    if(lp.started){
        int safe=op1_tape_current()==lp.bank&&!op1_tape_transport()&&!op1_tape_stefan();
        if(error&&safe){
            int ok=1;
            for(int i=0;i<LP_BLOCK;i++)((volatile int16_t*)lib_direct_rb)[i]=0;
            for(int t=0;t<4;t++)if(lp.started&(1<<t)){
                for(int i=0;i<lp.written;i+=LP_BLOCK){
                    int n=lp_count(i);
                    if(op1_tape_restore(t,lp.base+i,n,lib_direct_rb)!=n)ok=0;
                }
                if((lp.committed&(1<<t))&&op1_tape_clips_set(t,lp.old+lp.offset[t],lp.oldn[t])<0)ok=0;
            }
            if(!ok)error="check tape";
        }
        if(!safe)error="check tape";
        if(safe)for(int t=0;t<4;t++)if(lp.started&(1<<t))
            op1_tape_tool_edit(t,lp.base,lp.base+lh.len,0);
    }
    if(!error&&!saving)lp.armed=0;
    lp.started=0;lp.state=LP_IDLE;lp.cancel=0;
    op1_save_clock_show(0,-1,-1);op1_save_clock_word(0);
    op1_toast(error?error:saving?"loop saved":"loop dropped");op1_screen_redraw();
}
static void lp_service(void){
    if(lp.held){
        uint32_t elapsed=CYCLES()-lp.since;
        if(elapsed>=LP_HOLD){lp.swallow=1;lp.held=0;lp.request=LP_SAVE;}
        else if(elapsed>40000000u){
            op1_save_clock_word("LOOP");op1_save_clock_show(0,-1,320-elapsed/1000000u);
        }
    }
    if(!lp.state&&lp.request){
        int request=lp.request;lp.request=0;
        lp.pos=lp.started=lp.committed=lp.written=0;lp.bank=op1_tape_current();
        if(lp.cancel||op1_tape_transport()||op1_tape_stefan()||op1_tape_flush()<0){
            lp_finish("tape busy");return;
        }
        const char *err=request==LP_SAVE?lp_begin_save():lp_begin_drop();
        if(err){lp_finish(err);return;}
        lp.crc=snap_sum(~0u,&lh,sizeof lh);
    }
    if(!lp.state)return;
    if(lp.cancel||lp.bank!=op1_tape_current()||op1_tape_transport()||op1_tape_stefan()){
        lp_finish("cancelled");return;
    }
    int n=lp_count(lp.pos),size=n*8,at=lp.base+lp.pos;
    int16_t *buf=lib_direct_rb;
    op1_save_clock_word(lp.state==LP_SAVE?"SAVING":lp.state==LP_CHECK?"CHECK":"DROP");
    op1_save_clock_show(0,-1,320-(int)((unsigned)lp.pos/(1+lh.len/320)));
    if(lp.state==LP_SAVE){
        for(int t=0;t<4;t++)if(op1_tape_read(t,at,n,buf+t*n)!=n){lp_finish("read failed");return;}
        if(op1_file_write(lp.fd,buf,size)!=size){lp_finish("write failed");return;}
    }else{
        if(!lp_read(lp.fd,buf,size)){lp_finish("read failed");return;}
        if(lp.state==LP_WRITE)lp.written=lp.pos+n;
        for(int t=0;t<4;t++)if(lp.channels&(1<<t)){
            if(lp.state==LP_CHECK){
                if(op1_tape_read(t,at,n,buf+TE_STEP)!=n){lp_finish("tape busy");return;}
                for(int i=0;i<n;i++)if(buf[TE_STEP+i]){lp_finish("audio present");return;}
            }else if(op1_tape_restore(t,at,n,buf+t*n)!=n){lp_finish("write failed");return;}
        }
    }
    lp.crc=snap_sum(lp.crc,buf,size);lp.pos+=n;
    if(lp.pos<lh.len)return;
    uint32_t end=~lp.crc;
    if(lp.state==LP_SAVE){lp_finish(op1_file_write(lp.fd,&end,4)==4?0:"write failed");return;}
    uint32_t tag;
    if(!lp_read(lp.fd,&tag,4)||tag!=end){lp_finish("bad checksum");return;}
    if(lp.state==LP_CHECK){
        if(op1_file_seek(lp.fd,sizeof lh,0)!=(int)sizeof lh){lp_finish("seek failed");return;}
        lp.state=LP_WRITE;lp.pos=0;lp.crc=snap_sum(~0u,&lh,sizeof lh);
        for(int t=0;t<4;t++)if(lp.channels&(1<<t)){
            if(op1_tape_tool_edit(t,lp.base,lp.base+lh.len,1)<0){lp_finish("tape busy");return;}
            lp.started|=1<<t;
        }
        return;
    }
    for(int t=0;t<4;t++)if(lp.channels&(1<<t)){
        lp.committed|=1<<t;
        if(!lp_commit_rows(t)){lp_finish("clip error");return;}
    }
    op1_tape_notes_stale(lp.channels);
    lp_finish(0);
}

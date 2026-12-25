/* Validate source and destination before direct restore. LOAD replaces unsaved work. */
#define RS_END 0xf23fa0
enum { RS_IDLE,RS_APPEND,RS_REPLACE,RS_BLANK };
static volatile int rs_menu,rs_choice,rs_mode,rs_writing;
static int rs_slot,rs_base,rs_old_n[4],rs_old_size,rs_old_end,rs_old_total;
static int rs_marks,rs_mark[32],rs_progress,rs_total,rs_cursor,rs_channel,rs_part,rs_clear;
static op1_tape_clip rs_old[512];

static void rs_reset(void){
    rs_mode=rs_menu=rs_choice=rs_writing=0;
}
static int rs_read_old(void){
    int n=0;rs_old_end=rs_old_size=0;
    for(int t=0;t<4;t++){
        int k=op1_tape_clips_get(t,rs_old+n,512-n);
        if(k<0||k>512-n)return 0;
        rs_old_n[t]=k;int last=0;
        while(k--){
            const op1_tape_clip*c=rs_old+n++;
            if(c->start<last||c->stop<=c->start||c->stop>RS_END)return 0;
            rs_old_size+=c->stop-c->start;last=c->stop;
        }
        if(last>rs_old_end)rs_old_end=last;
    }
    rs_old_total=n;return 1;
}
static int rs_add_marker(int v){
    if(v<0||v>RS_END)return 0;
    int i=0;while(i<rs_marks&&rs_mark[i]<v)i++;
    if(i<rs_marks&&rs_mark[i]==v)return 1;
    if(rs_marks>=32)return 0;
    for(int j=rs_marks;j>i;j--)rs_mark[j]=rs_mark[j-1];
    rs_mark[i]=v;rs_marks++;return 1;
}
static const char *rs_plan(void){
    if(!rs_read_old())return "tape busy";
    rs_base=rs_mode==RS_APPEND?rs_old_end:0;
    if(shd.end>RS_END-rs_base)return "tape too short";
    if(shd.marks<0||shd.marks>32||shd.loop<0||shd.loop>1||
       shd.lo<0||shd.hi<shd.lo||shd.hi>RS_END)return "bad map";
    if(shd.loop&&shd.hi>RS_END-rs_base)return "loop too long";
    int minimum=0xdc8;
#ifndef OP1_HOST
    minimum=*(volatile int32_t*)0x01AA7360; /* R434 kn_clips.c */
    if(minimum<1||minimum>RS_END)return "clip size";
#endif
    int n=0,max=0,sum=0;
    for(int t=0;t<4;t++){
        int k=shd.count[t],last=0;
        if(k<0||k>512-n)return "bad map";
        while(k--){
            const op1_tape_clip*c=&shd.clip[n++];
            if(c->start<last||c->stop<=c->start||c->stop>RS_END||c->stop-c->start<minimum)return "invalid clip";
            sum+=c->stop-c->start;last=c->stop;
        }
        if(last>max)max=last;
    }
    if(!n||max!=shd.end||sum!=shd.frames)return "bad map";
    if(rs_mode==RS_APPEND&&n+rs_old_total>512)return "clip limit";
    rs_marks=0;
    if(rs_mode==RS_APPEND){
        if(tm_n<0||tm_n>32)return "marker limit";
        for(int i=0;i<tm_n;i++)if(!rs_add_marker(tm_pos[i]))return "marker limit";
    }
    for(int i=0;i<shd.marks;i++){
        if(shd.mark[i]<0||shd.mark[i]>RS_END-rs_base||(i&&shd.mark[i]<=shd.mark[i-1]))return "marker range";
        if(!rs_add_marker(rs_base+shd.mark[i]))return "marker limit";
    }
    unsigned need=shd.frames*2u+(32u<<20);
    if(op1_flash_free()<need)return "low space";
    return 0;
}
static int rs_set_markers(void){
#ifndef OP1_HOST
    static char sql[370];
    char*p=lib_cat(sql,"INSERT OR REPLACE INTO op1rmarkers VALUES (");
    *p++='1'+(snap_bank&3);*p++=',';*p++=39;
    for(int i=0;i<rs_marks;i++){if(i)*p++=',';p=lib_u(p,rs_mark[i]);}
    *p++=39;*p++=')';*p=0;
    void *db=((void *(*)(void))0x0196DD44)();
    if(!db||op1_db_write(db,"CREATE TABLE IF NOT EXISTS op1rmarkers (id INTEGER PRIMARY KEY, data TEXT NOT NULL)")||op1_db_write(db,sql))return 0;
#endif
    tm_n=0;for(int i=0;i<rs_marks;i++)tm_pos[i]=rs_mark[i];tm_n=rs_marks;return 1;
}
#ifdef OP1_HOST
static int rs_host_bpm;
#endif
static void rs_tempo(int v){
    if(v<400||v>2200)return;
#ifdef OP1_HOST
    rs_host_bpm=v;
#else
    /* Same fine knob, coarse knob and tempo notification as HK kn_tapes.c. */
    ((void*(*)(void))0x01A5ED44)();
    ((void(*)(void*,int32_t))0x019696E8)((void*)0x01B60E18,v);
    ((void(*)(void*,int32_t))0x019696E8)((void*)0x01B60D98,v/10);
    ((void(*)(float))0x01A5E9A4)((float)v/10.0f);
#endif
}
static int rs_commit(void){
    int off=0,a=0;
    /* Free clip pool entries first on a replacement. Append retains the
       original rows before adding new ones to each track. */
    if(rs_mode==RS_REPLACE)for(int t=0;t<4;t++)if(op1_tape_clips_set(t,0,0)<0)return 0;
    for(int t=0;t<4;t++){
        int k=0;
        if(rs_mode==RS_APPEND){
            for(int j=0;j<rs_old_n[t];j++,k++){
                stage[k].start=rs_old[a+j].start;stage[k].stop=rs_old[a+j].stop;
            }
            a+=rs_old_n[t];
        }
        for(int j=0;j<shd.count[t];j++,k++,off++){
            stage[k].start=rs_base+shd.clip[off].start;stage[k].stop=rs_base+shd.clip[off].stop;
        }
        if(shd.count[t]&&op1_tape_clips_set(t,stage,k)<0)return 0;
    }
    if(rs_mode==RS_REPLACE||shd.loop){
        if(op1_tape_loop_set(shd.loop,rs_base+shd.lo,rs_base+shd.hi)<0)return 0;
    }
    if(rs_mode==RS_REPLACE)rs_tempo(shd.bpm10);
    op1_tape_pos_set(rs_base);
    if(rs_mode==RS_REPLACE)op1_tape_notes_stale(15);
    return rs_set_markers()?1:2;
}
static void snap_begin(void);
static void rs_verified(void){
    const char*why=rs_plan();
    if(why){snap_finish(0,why);return;}
    if(op1_file_seek(snap_fd,sizeof shd,0)!=sizeof shd){
        snap_finish(0,"check source");return;
    }
    rs_clear=rs_mode==RS_REPLACE&&rs_old_total;
    rs_total=shd.frames+(rs_clear?rs_old_size:0);
    rs_cursor=rs_channel=rs_part=rs_progress=0;
    snap_check=0;snap_pct=0;rs_writing=1;op1_screen_redraw();
}
static void rs_step(void){
    if(rs_progress==rs_total){
        int ok=rs_commit();
        snap_finish(ok,ok==2?"check markers":!ok?"map error":rs_mode==RS_APPEND?"appended":"restored");return;
    }
    int *cnt=rs_clear?rs_old_n:shd.count;
    while(rs_channel<4&&rs_cursor>=cnt[rs_channel]){
        rs_cursor-=cnt[rs_channel];rs_channel++;
    }
    if(rs_channel==4){
        if(!rs_clear){snap_finish(0,"index error");return;}
        rs_clear=0;rs_channel=rs_cursor=rs_part=0;return;
    }
    int idx=rs_cursor;for(int i=0;i<rs_channel;i++)idx+=cnt[i];
    const op1_tape_clip*c=(rs_clear?rs_old:shd.clip)+idx;
    int at=c->start+rs_part,n=c->stop-at;
    if(n>8192)n=8192;
    if(rs_clear){
        for(int i=0;i<n;i++)((volatile int16_t*)lib_direct_rb)[i]=0;
    }else if(op1_file_read(snap_fd,lib_direct_rb,n*2)!=n*2){snap_finish(0,"read failed");return;}
    if(op1_tape_restore(rs_channel,at+(rs_clear?0:rs_base),n,lib_direct_rb)!=n){
        snap_finish(0,"write failed");return;
    }
    rs_progress+=n;rs_part+=n;
    if(at+n==c->stop){rs_part=0;rs_cursor++;}
    int pct=rs_progress/(rs_total/100+1);
    if(pct!=snap_pct){snap_pct=pct;op1_screen_redraw();}
}

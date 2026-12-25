#include <math.h>
/* Host-only integration harness. Device services are mocks, not hardware. */
#define OP1_HOST
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
int op1_out_post_set2(void (*fn)(int16_t *,int16_t *));
#include "pair/library/library.c"
static op1_input_observer_fn observer;
int op1_input_observe_at(op1_input_observer_fn fn,int prio){assert(!observer&&prio==OP1_INPUT_READ);observer=fn;return 0;}
int op1_input_unobserve(op1_input_observer_fn fn){assert(fn==observer);observer=0;return 0;}
const kn_fat_dev_t kn_img_dev={0};
int32_t op1_tape_bpm10(void){return 1200;}
static int longclip,failread,noheap;
static int transport, selected_track=2, active_files, pos, copies, mask, close_calls, last, removed;
static int tape_id=1, use_clip, name_auto, saved, file3, writing, filefail, names, tape_reads, tape_writes;
static int32_t head, read_start, read_len;
static int16_t saved_audio[70000];
static char name2[15]="beat",name3[15];
static void (*name_done)(const char*,int);
static int special;static int16_t external[128];static int16_t clip[128], clipboard[128],work_audio[128];
static int fpos[5],flen[5],fopen_mock[5],clock_count=-1;
static int owns,style=1,positive,done_tick;
void op1_edit_owns_turns(int on){owns=on;}
static const char *clock_word;
void op1_save_clock_show(int kind,int slot,int count){clock_count=count;if(count>0)positive++;if(count==-2)done_tick++;}
void op1_save_clock_word(const char*word){clock_word=word;}
static void (*preview)(int16_t *,int16_t *);
int op1_out_post_set2(void (*fn)(int16_t *,int16_t *)){assert(!preview);preview=fn;return 0;}
int op1_tape_transport(void){return transport;}
int op1_tape_stefan(void){return 0;}
int op1_tape_track(void){return selected_track;}
int32_t op1_tape_pos_get(void){return head;}
int op1_tape_current(void){return tape_id;}
int32_t op1_setting_value(const char*f,const char*k){return !strcmp(k,"style")?style:name_auto;}

static int32_t lo=100,hi=9321;
static int16_t tracks[4][32768];
static op1_tape_clip clips[4][512];
static int counts[4],fail_track=-1,events,stale;
int op1_tape_loop_get(int *on,int32_t *a,int32_t *b){if(on)*on=1;*a=lo;*b=hi;return 1;}
int op1_tape_flush(void){return 0;}
int op1_tape_clips_get(int t,op1_tape_clip *o,int n){
 assert(n>=counts[t]);memcpy(o,clips[t],counts[t]*sizeof *o);return counts[t];}
int op1_tape_clips_set(int t,const op1_tape_clip *o,int n){
 assert(n<=512);memcpy(clips[t],o,n*sizeof *o);counts[t]=n;return 0;}
int op1_tape_tool_edit(int t,int32_t a,int32_t b,int before){
 events+=before?1:-1;event(OP1_EV_TAPE_EDIT,OP1_TAPE_TOOL);return 0;}
void op1_tape_notes_stale(int m){stale=m;}
int op1_tape_read(int t,int32_t a,int32_t n,int16_t *d){
 assert(a>=0&&a+n<=32768);memcpy(d,tracks[t]+a,n*2);return n;}
int op1_tape_restore(int t,int32_t a,int32_t n,const int16_t *d){
 if(fail_track==t){fail_track=-1;return -1;}
 assert(a>=0&&a+n<=32768);memcpy(tracks[t]+a,d,n*2);tape_writes++;return n;}
void *op1_heap_alloc(unsigned n){return noheap?0:malloc(n);}
void op1_heap_free(void *p){free(p);}
void op1_toast(const char *s){}
void op1_toast_kind(int kind,const char*s){}
static int seq,order[65];
static int mixed,record_dir,record_exists;
static char recname[48],newtake[48];static int movefail;static int16_t moved[70000];

static int dirtest,di,sub,turn_on_scan;
static int stk[60][3],lev,tree;
static void mock_close_dir(void){assert(lev>0);--lev;di=stk[lev][0];sub=stk[lev][1];record_dir=stk[lev][2];}
static int mock_open_dir(const char*p){
    assert(!strcmp(p,RECORD_DIR)||strstr(p,"/yaffs2/user/audio/preset_")==p||strstr(p,"/yaffs2/user/library")==p);
    if(turn_on_scan){int d=turn_on_scan;turn_on_scan=0;assert(navigating);lib_knob(0,d);}
    if(!dirtest)return 0;
    stk[lev][0]=di;stk[lev][1]=sub;stk[lev++][2]=record_dir;
    record_dir=!strcmp(p,RECORD_DIR);di=0;sub=strstr(p,"/kit")!=0||strstr(p,"/PO35")!=0;return dirtest;
}
static const char *mock_next(int*t,int*z){
    *t=1;*z=256;
    if(tree){
        int i=di++;
        if(lev==1){*t=3;return i==0?"empty":i==1?"kit":0;}
        if(lev==2&&!sub)return 0;
        if(lev==2){*t=3;return i==0?"child":0;}
        return i==0?"hit.raw":0;
    }
    if(record_dir){*z=flen[3];return di++==0&&record_exists?recname:0;}
    if(mixed){
        static char file[16];int j=di++;
        if(j<61){snprintf(file,sizeof file,"f%d.raw",j);return file;}
        *t=3;return j==61?"PO35":j==62?"kit":0;
    }
    switch(di++){
        case 0:*t=3;return ".deleted";
        case 1:return "test.aif";
        case 2:*z=5;return "bad.raw";
        case 3:if(!sub){*t=3;return special?"PO35":"kit";}return "hit.raw";
        case 4:return "beat.raw";
        default:return 0;
    }
}
int32_t op1_setting_get(const char *f,const char*k,int32_t d){if(!strcmp(k,"addseq"))return seq;if(!strncmp(k,"added.",6))return order[atoi(k+6)];return last;}
void op1_setting_set(const char*f,const char*k,int32_t v){if(!strcmp(k,"addseq"))seq=v;else if(!strncmp(k,"added.",6))order[atoi(k+6)]=v;else last=v;}
int op1_setting_get_str(const char*f,const char*k,char*out,int n){if(!strcmp(k,"clip.1")&&!removed){snprintf(out,n,"bass");return 4;} if(!strcmp(k,"clip.2")){snprintf(out,n,"%s",name2);return strlen(name2);}if(!strcmp(k,"clip.3")&&saved){snprintf(out,n,"%s",name3);return strlen(name3);}return 0;}
void op1_setting_set_str(const char*f,const char*k,const char*v){if(!strcmp(k,"clip.3")){saved=!!v[0];snprintf(name3,sizeof name3,"%s",v);}if(!strcmp(k,"clip.2"))snprintf(name2,sizeof name2,"%s",v);}
static int exists;
int op1_file_open(const char *p,int flags){
 if(strstr(p,LP_ROOT "/")){
   if(strcmp(p,LP_ROOT "/1.loop")||(!flags&&!exists))return -1;
   if(flags){assert(!exists);exists=1;flen[3]=0;}
   assert(!fopen_mock[3]);active_files++;fopen_mock[3]=1;fpos[3]=0;return 3;
 }
    if(strstr(p,RECORD_DIR "/")){
        const char *name=strrchr(p,'/')+1;
        if(record_exists&&strcmp(name,recname)){
            if(!strcmp(name,"existing.raw")){assert(!flags);assert(!fopen_mock[4]);active_files++;fopen_mock[4]=1;return 4;}
            if(flags){assert(!*newtake);strcpy(newtake,name);flen[4]=0;}
            if(strcmp(name,newtake))return -1;
            assert(!fopen_mock[4]);active_files++;fopen_mock[4]=1;fpos[4]=0;return 4;
        }
        if(!flags&&(!record_exists||strcmp(name,recname)))return -1;
        if(flags){assert(!record_exists);record_exists=1;strcpy(recname,name);flen[3]=0;}
        assert(!fopen_mock[3]);active_files++;fopen_mock[3]=1;fpos[3]=0;return 3;
    }
    if(special&&!strcmp(p,"/yaffs2/user/library/PO35/hit.raw")){
        assert(!flags&&!fopen_mock[4]);active_files++;fopen_mock[4]=1;fpos[4]=0;flen[4]=256;return 4;
    }
    if(strstr(p,"/preset_")||strstr(p,"/user/library/")){assert(!flags);if(strstr(p,"/beat.raw")||strstr(p,"/hit.raw"))p="/2.raw";else return -1;}
    int f=strstr(p,"edit-work.raw")?4:strstr(p,"/3.raw")?3:strstr(p,"/2.raw")?2:strstr(p,"/1.raw")?1:0;
    if(!f||fopen_mock[f])return -1;
    if(f==3&&flags){if(filefail)return -1;file3=1;flen[f]=0;}
    else if(f==4&&flags){if(filefail)return -1;flen[f]=0;}
    else if((f==1&&!removed)||f==2||(f==3&&file3)){if(f<3)flen[f]=f==2&&longclip?longclip*2:sizeof clip;}
    else return -1;
    active_files++;fopen_mock[f]=1;fpos[f]=0;return f;
}
int op1_file_close(int f){assert(f>0&&fopen_mock[f]);active_files--;fopen_mock[f]=0;close_calls++;return 0;}
int32_t op1_file_seek(int f,int32_t off,int w){assert(fopen_mock[f]);fpos[f]=w==2?flen[f]+off:off;return fpos[f];}
static int16_t *filedata(int f){return f==4&&*newtake?moved:special&&f==4?external:f==3?saved_audio:f==4?work_audio:clip;}
static int partial_reads;
int op1_file_read(int f,void*d,int n){if(partial_reads&&n>32)n=32;assert(fopen_mock[f]);if(fpos[f]+n>flen[f])return -1;if(failread)return -1;
 if(f==2&&longclip){for(int i=0;i<n/2;i++)((int16_t*)d)[i]=(int16_t)(fpos[f]/2+i);}
 else memcpy(d,(char*)filedata(f)+fpos[f],n);fpos[f]+=n;return n;}
int op1_file_write(int f,const void*d,int n){if(movefail&&f==4)return -1;assert(fopen_mock[f]&&f>=3&&fpos[f]+n<=(f==3||*newtake?sizeof saved_audio:sizeof clip));memcpy((char*)filedata(f)+fpos[f],d,n);fpos[f]+=n;if(fpos[f]>flen[f])flen[f]=fpos[f];return n;}
int op1_file_unlink(const char*p){if(strstr(p,LP_ROOT "/")){exists=0;return 0;}
 if(strstr(p,RECORD_DIR "/")){
    const char*n=strrchr(p,'/')+1;
    if(!strcmp(n,recname)){
        if(!*newtake)record_exists=0;
        else{strcpy(recname,newtake);flen[3]=flen[4];memcpy(saved_audio,moved,flen[4]);}
    }else assert(*newtake&&!strcmp(n,newtake));
    *newtake=0;return 0;
 }
if(strstr(p,"edit-work.raw")){flen[4]=0;return 0;}if(strstr(p,"/3.raw")){file3=0;flen[3]=0;return 0;}removed++;return 0;}
int op1_file_mkdir(const char*p){return 0;}
uint32_t op1_flash_free(void){return 16000000;}
int op1_sampler_preset_room(void){return 0;}
int op1_sampler_preset_add(const char*n,int32_t s){return -1;}
int op1_text_entry(const op1_text_entry_t *te){names++;name_done=te->done;return 0;}
void op1_text_entry_close(int ok){if(name_done){void(*cb)(const char*,int)=name_done;name_done=0;cb("",ok);}}
int op1_clipboard_info(int *ch,int32_t *n){if(!copies)return 0;*ch=mask;*n=128;return 1;}
int op1_clipboard_write(int ch,int32_t n){assert(n>0&&n<=128);copies++;mask=ch;return 0;}
int16_t *op1_clipboard_slot(int ch){assert(ch==selected_track);return clipboard;}

extern void kn_link_begin(const op1_feature_t*),kn_link_end(void),kn_link_freeze(void);
static void step(void){for(int i=0;i<5;i++)event(OP1_EV_SERVICE,0);}
static int k(int code,int pressed,int shift){op1_input e={.type=OP1_IN_KEY,.code=code,.pressed=pressed,.shift=shift,.mode=2};return input(&e);}
static void tap(int code){k(code,1,0);step();k(code,0,0);step();}
static void arm_save(void){
 assert(k(10,1,1));host_cycles+=LP_HOLD;step();assert(k(10,0,1));step();
}
int main(void){
 kn_link_begin(&FEATURE_library);event(OP1_EV_REGISTER,0);kn_link_end();kn_link_freeze();event(OP1_EV_BOOT_DONE,0);
 for(int t=0;t<4;t++){
    counts[t]=2;clips[t][0]=(op1_tape_clip){0,4400};clips[t][1]=(op1_tape_clip){4800,10000};
    for(int i=0;i<10000;i++)if(i<4400||i>=4800)tracks[t][i]=100*(t+1)+i%50;
 }
 assert(k(10,1,1));host_cycles+=LP_HOLD-1;assert(k(10,0,1));step();assert(!exists);
 hi=lo;arm_save();assert(!exists);hi=9321;
 host_cycles=0xfffffffeu;arm_save();assert(exists&&!tape_writes&&!active_files);
 assert(lh.len==9221&&lh.bpm==1200&&lh.rows[0].start==0&&lh.rows[1].stop==9221);
 assert(k(KEY_TAPE,1,1));step();k(KEY_TAPE,0,0);step();
 assert(lib.on&&preview);op1_input turn={.type=OP1_IN_KNOB,.code=0,.delta=1024,.mode=2};
 input(&turn);step();assert(lib_source==SRC_LOOPS&&lib.n==1);
 turn.code=1;input(&turn);step();assert(lib.pv);
 int16_t l[64],r[64];
 for(int j=0;j<340;j++){
    preview(l,r);
    for(int i=0;i<64;i++){
        int p=lo+(j*64+i)%9221;
        assert(l[i]==r[i]&&l[i]==(tracks[0][p]+tracks[1][p]+tracks[2][p]+tracks[3][p])/4);
    }
    step();
 }
 tap(7);tap(9);assert(lp.mask==5);tap(0x22);preview(l,r);assert(l[0]==100);
 tap(6);tap(8);tap(10);assert(!lp.armed&&lib.on);
 tap(6);tap(8);tap(10);assert(!lib.on&&lp.armed&&lp.channels==5&&!active_files);
 head=100;tap(11);assert(!tape_writes);
 head=LP_END-1;tap(11);assert(!tape_writes);
 head=12000;tracks[0][head+5000]=1;tap(11);assert(!tape_writes);tracks[0][head+5000]=0;
 saved_audio[3100]^=1;tap(11);assert(!tape_writes);saved_audio[3100]^=1;
 fail_track=2;tap(11);assert(!events&&lp.armed);
 for(int t=0;t<4;t++)for(int i=head;i<head+9221;i++)assert(tracks[t][i]==0);
 partial_reads=1;tap(11);assert(!lp.armed&&!events&&!active_files&&stale==5);
 for(int t=0;t<4;t++){
    assert(counts[t]==(t%2?2:4));
    for(int i=0;i<9221;i++)assert(tracks[t][head+i]==(t%2?0:tracks[t][lo+i]));
    if(!(t%2))assert(clips[t][2].start==head&&clips[t][3].stop==head+9221);
 }
 for(int m=1;m<=15;m++){
    for(int t=0;t<4;t++){
        counts[t]=2;memset(tracks[t]+head,0,9221*2);
        if(!(m&(1<<t)))tracks[t][head]=12345;
    }
    assert(k(KEY_TAPE,1,1));step();k(KEY_TAPE,0,0);step();
    turn.code=0;input(&turn);step();assert(lib_source==SRC_LOOPS);
    for(int t=0;t<4;t++)if(!(m&(1<<t)))tap(6+t);
    tap(10);assert(lp.channels==m&&lp.armed);
    tap(11);assert(stale==m&&!lp.armed&&!events&&!active_files);
    for(int t=0;t<4;t++){
        assert(counts[t]==((m&(1<<t))?4:2));
        for(int i=0;i<9221;i++)
            assert(tracks[t][head+i]==((m&(1<<t))?tracks[t][lo+i]:i?0:12345));
    }
 }
 puts("PASS all 15 non-empty track masks");
 puts("PASS Loops capture, edge trim, wrap, preview, track mask, protected Drop, CRC, rollback, partial reads");
}

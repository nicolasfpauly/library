/* 1.9.1. R246 read-only directory walk, ABI from Hundekraft kn_storage.c.
   Use the file services for PCM. Never pass a browser path to a writer. */
static char folder[120], leaf[LIB_MAX][48];
static int rootlen, depthlen, page_skip;
static volatile int nav_target;
static volatile uint8_t navigating;
static int blen(const char*s){int i=0;while(s[i])i++;return i;}
static int eligible(const char *s){
    if(!*s||*s=='.')return 0;
    int i=0;for(;s[i];i++){
        int c=s[i];
        if(i>=47||!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c==' '||c=='_'||c=='-'||c=='.'))return 0;
    }
    return i;
}
static int raw_ext(const char*s,int n){
    return n>4&&s[n-4]=='.'&&(s[n-3]|32)=='r'&&(s[n-2]|32)=='a'&&(s[n-1]|32)=='w';
}
#ifdef OP1_HOST
static int mock_open_dir(const char*);
static const char *mock_next(int*,int*);
#define BOPEN(p) ((void*)(uintptr_t)mock_open_dir(p))
static void mock_close_dir(void);
#define BCLOSE(d) mock_close_dir()
#define BNEXT(d,t,z) mock_next(t,z)
#else
#include "audio_dir.h"
#endif
static void row_add(int i,const char*s,int n,int len){
    lib.e[i].idx=65+i;lib.e[i].len=len;lib_cat(leaf[i],s);
    char *p=lib.e[i].name;
    if(!len)*p++='/';
    while(n-->0&&p<lib.e[i].name+LIB_NAME)*p++=*s++;
    *p=0;
}
enum { SRC_RECORD=1,SRC_LIBRARY,SRC_SAMPLER,SRC_DRUM,SRC_LOOPS,SRC_TAPES,NAV_ENTER };
#define RECORD_DIR "/yaffs2/user/recording"
/* HK stores the audio portion separately, as headerless mono s16.
   Never reject an attack because it starts with silence. */
static int has_pcm(const char *dir,const char *name,int bytes){
    char path[120];static int16_t block[512];
    lib_cat(lib_cat(lib_cat(path,dir),"/"),name);
    int fd=op1_file_open(path,OP1_FILE_READ);
    if(fd<0)return 0;
    int ok=0;
    while(bytes>0&&!ok){
        int n=op1_file_read(fd,block,bytes>1024?1024:bytes);
        if(n<=0)break;
        for(int k=0;k<n;k++)if(((uint8_t*)block)[k]){ok=1;break;}
        bytes-=n;
    }
    op1_file_close(fd);return ok;
}
/* Only Sampler/Drum. Iterative walk bounded by the same path limit as navigation.
   Never retain directory entry pointers across reads. */
static int playable_folder(const char *name){
    static char path[120];
    static void *handles[60];
    static unsigned char offsets[60];
    int level=0,found=0;
    lib_cat(lib_cat(lib_cat(path,folder),"/"),name);
    offsets[0]=blen(path);
    handles[0]=BOPEN(path);
    while(level>=0){
        int t,z;
        const char *s=handles[level]?BNEXT(handles[level],&t,&z):0;
        if(!s){
            if(handles[level])BCLOSE(handles[level]);
            if(--level>=0)path[offsets[level]]=0;
            continue;
        }
        int n=eligible(s),pos=offsets[level];
        if(!n||pos+1+n>=120)continue;
        if(t==1 && raw_ext(s,n) && z>=4 && !(z&1) && z<=2*LIB_CB_MAX && has_pcm(path,s,z)){
            found=1;break;
        }
        if(t==3 && level<59){
            lib_cat(lib_cat(path+pos,"/"),s);
            offsets[++level]=pos+1+n;
            handles[level]=BOPEN(path);
        }
    }
    while(level>=0){BCLOSE(handles[level]);level--;}
    return found;
}
#include "snapshot.h"
#include "../library/loops.h"
static void browse_scan(int src,int action){
    int i=lib.sel;
    if(src==SRC_LOOPS){lp_scan();return;}
    if(src==SRC_TAPES){snap_scan(0);return;}
    if(!src){lib_source=0;lib.sel=0;lib_refresh();return;}
    if(!action){
        lib_cat(folder,src==SRC_RECORD?RECORD_DIR:src==SRC_LIBRARY?"/yaffs2/user/library":src==SRC_SAMPLER?"/yaffs2/user/audio/preset_synth":"/yaffs2/user/audio/preset_drum");
        rootlen=depthlen=blen(folder);page_skip=0;
    }else if(action==1&&i<lib.n){
        int len=lib.e[i].len;
        if(len==-2)page_skip+=60;
        else if(len==-3){if(page_skip>=60)page_skip-=60;}
        else if(len==-1){
            while(depthlen>rootlen&&folder[depthlen-1]!='/')depthlen--;
            if(depthlen>rootlen)depthlen--;
            folder[depthlen]=0;page_skip=0;
        }else if(!len&&depthlen+1+blen(leaf[i])<120){
            lib_cat(lib_cat(folder+depthlen,"/"),leaf[i]);depthlen=blen(folder);page_skip=0;
        }
    }
    lib.n=0;lib.sel=0;lib_source=src;
    int n=0;
    if(src==SRC_RECORD&&!page_skip)row_add(n++,"+ new",5,-4);
    if(depthlen>rootlen)row_add(n++,"..",2,-1);
    if(page_skip)row_add(n++,"< prev",6,-3);
    int count=0,more=0;
    for(int pass=0;pass<(src==SRC_LIBRARY?2:1)&&!more;pass++){
        void*d=BOPEN(folder);if(!d)break;
        int t,z;const char*s;
        while((s=BNEXT(d,&t,&z))){
            if(src==SRC_LIBRARY&&t!=(pass?1:3))continue;
            if(src==SRC_RECORD&&t!=1)continue;
            int l=eligible(s);
            if(!l||depthlen+1+l>=120)continue;
            if(t==1){
                if(!raw_ext(s,l)||z<4||(z&1)||z>2*LIB_CB_MAX)continue;
                if(src>=SRC_SAMPLER&&!has_pcm(folder,s,z))continue;
            }else if(t!=3)continue;
            else if(src>=SRC_SAMPLER){
                char candidate[48];lib_cat(candidate,s);
                if(!playable_folder(candidate))continue;
                if(count++<page_skip)continue;
                if(count>page_skip+60){row_add(n++,"> next",6,-2);more=1;break;}
                row_add(n++,candidate,l,0);continue;
            }
            if(count++<page_skip)continue;
            if(count>page_skip+60){row_add(n++,"> next",6,-2);more=1;break;}
            row_add(n++,s,l-(t==1?4:0),t==1?z/2:0);
        }
        BCLOSE(d);
    }
    lib.n=n;
}
static int entry_path(char *path,int id){
    if(id<1)return -1;
    if(id<=64)lib_path(path,id);
    else{
        int i=id-65;
        if(i>=lib.n||lib.e[i].len<=0||depthlen+1+blen(leaf[i])>=120)return -1;
        lib_cat(lib_cat(lib_cat(path,folder),"/"),leaf[i]);
    }
    return 0;
}
static int read_entry(int id){
    char path[120];
    return entry_path(path,id)<0?-1:op1_file_open(path,OP1_FILE_READ);
}
/* Freeze the full path at key-down. Row numbers are local to a single directory. */
static struct {char path[120],dir[120];int src,len,skip,root,info;} chosen;
static int select_edit(void){
    int i=lib.sel,src=lib_source;
    if(i>=lib.n||lib.e[i].len<=0||src!=blue_cursor||navigating||lib.cmd)return 0;
    int id=lib.e[i].idx;
    if(src?(id!=65+i):(id<1||id>64))return 0;
    if(entry_path(chosen.path,id)<0)return 0;
    chosen.src=src;chosen.len=lib.e[i].len;chosen.info=lib_show_size;
    if(src){lib_cat(chosen.dir,folder);chosen.root=rootlen;chosen.skip=page_skip;}
    return 1;
}
static void restore_browser(void){
    navigating=1;
    lib_direct=1;lib.page=LP_LIST;lib.pv=0;lib_show_size=chosen.info;
    reset_source();
    if(chosen.src){
        lib_cat(folder,chosen.dir);rootlen=chosen.root;depthlen=blen(folder);
        page_skip=chosen.skip;blue_cursor=chosen.src;
        browse_scan(chosen.src,2);
    }else lib_refresh();
    for(int i=0; i<lib.n;i++){
        char path[120];if(entry_path(path,lib.e[i].idx)<0)continue;
        int j=0;while(path[j]&&path[j]==chosen.path[j])j++;
        if(!path[j]&&!chosen.path[j]){lib.sel=i;break;}
    }
    lib.on=1;navigating=0;
}
static void request_source(int src){
    if(src!=NAV_ENTER)blue_cursor=src;
    lib.pv=0;nav_target=src;lib.cmd=LC_BROWSE;
}

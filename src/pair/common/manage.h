/* Browser commands never address a different source by row number. */
static void lib_pv_service(void);
static struct {
    int src,idx,frames,skip,fd,out,pos;
    char old[120],dest[120],name[48];
} item;
static int same_name(const char*a,const char*b){
    while(*a&&*a==*b){a++;b++;}return *a==*b;
}
static int item_pick(void){
    int i=lib.sel;
    if(!lib.on||lib.page!=LP_LIST||(lib_source>SRC_RECORD&&lib_source!=SRC_LOOPS&&lib_source!=SRC_TAPES)||blue_cursor!=lib_source||
       i>=lib.n||lib.e[i].len<=0||lib.job||lib.dropping||lib.cmd||navigating)return 0;
    item.src=lib_source;item.idx=lib.e[i].idx;item.skip=page_skip;item.frames=lib.e[i].len;
    if(item.src==SRC_LOOPS){lib_cat(item.name,lib.e[i].name);lib_pv_stop();return 1;}
    if(item.src==SRC_TAPES){
        if(!i||item.idx<1||item.idx>=LIB_MAX)return 0;
        lib_cat(item.name,lib.e[i].name);return 1;
    }
    if(item.src){
        if(item.idx!=65+i||!same_name(folder,RECORD_DIR)||entry_path(item.old,item.idx)<0)return 0;
    }else if(item.idx<1||item.idx>64)return 0;
    lib_cat(item.name,item.src?leaf[i]:lib.e[i].name);
    lib_pv_stop();return 1;
}
static int item_current(void){
    int i=lib.sel;
    return lib.on&&item.src==lib_source&&blue_cursor==lib_source&&i<lib.n&&
        lib.e[i].idx==item.idx&&lib.e[i].len==item.frames&&
        (!item.src||item.src==SRC_LOOPS||item.src==SRC_TAPES||(same_name(folder,RECORD_DIR)&&item.skip==page_skip))&&
        same_name(item.name,item.src==SRC_RECORD?leaf[i]:lib.e[i].name);
}
static void rec_refresh(const char*name){
    int sel=lib.sel;
    browse_scan(SRC_RECORD,2);
    if(page_skip&&lib.n==1){page_skip-=60;browse_scan(SRC_RECORD,2);}
    if(name)for(int i=0;i<lib.n;i++)if(same_name(leaf[i],name)){sel=i;break;}
    lib.sel=sel<lib.n?sel:lib.n?lib.n-1:0;
}
/* R246 has no rename syscall. Copy in bounded passes, keeping the source
   until the destination is closed and its length has been verified. */
static void rec_move_finish(int ok){
    if(item.fd>=0&&op1_file_close(item.fd)<0)ok=0;
    if(item.out>=0&&op1_file_close(item.out)<0)ok=0;
    if(ok){
        int f=op1_file_open(item.dest,OP1_FILE_READ);
        ok=f>=0&&op1_file_seek(f,0,2)==item.frames*2;
        if(f>=0&&op1_file_close(f)<0)ok=0;
    }
    if(ok)ok=item_current()&&op1_file_unlink(item.old)==0;
    if(!ok&&item.out>=0)op1_file_unlink(item.dest);
    item.fd=item.out=-1;
    if(ok)rec_refresh(item.dest+sizeof(RECORD_DIR));
    lib.job=LJ_NONE;op1_toast(ok?"renamed":"not renamed");
}
static void rec_move_step(void){
    int n=item.frames*2-item.pos;
    if(n>8192)n=8192;
    if(!item_current()||op1_file_read(item.fd,lib_direct_rb,n)!=n||
       op1_file_write(item.out,lib_direct_rb,n)!=n){rec_move_finish(0);return;}
    item.pos+=n;
    if(item.pos==item.frames*2)rec_move_finish(1);
}
static int folded_equal(const char*a,const char*b){
    while(*a&&*b){
        int x=*a++,y=*b++;
        if(x>='A'&&x<='Z')x+=32;
        if(y>='A'&&y<='Z')y+=32;
        if(x!=y)return 0;
    }
    return *a==*b;
}
static void rec_move_start(void){
    if(!eligible(lib_nm)||lib_nm[0]==' '){op1_toast("invalid name");return;}
    char *s=lib_cat(item.dest,RECORD_DIR "/");
    lib_cat(lib_cat(s,lib_nm),".raw");
    if(same_name(s,item.name))return;
    void*d=BOPEN(RECORD_DIR);
    if(!d){op1_toast("folder unavailable");return;}
    int t,z;const char *p;int exists=0;
    while((p=BNEXT(d,&t,&z)))if(!same_name(p,item.name)&&folded_equal(s,p)){exists=1;break;}
    BCLOSE(d);
    int check=op1_file_open(item.dest,OP1_FILE_READ);
    if(check>=0){op1_file_close(check);exists=1;}
    if(exists){op1_toast("name taken");return;}
    if(op1_flash_free()<(unsigned)item.frames*2+0x40000u){op1_toast("no room");return;}
    item.pos=0;item.out=-1;
    item.fd=op1_file_open(item.old,OP1_FILE_READ);
    if(item.fd<0||op1_file_seek(item.fd,0,2)!=item.frames*2||op1_file_seek(item.fd,0,0)!=0){
        rec_move_finish(0);return;
    }
    int f=op1_file_open(item.dest,OP1_FILE_WRITE|OP1_FILE_CREATE);
    if(f<0||op1_file_seek(f,0,2)!=0){
        if(f>=0)op1_file_close(f);
        rec_move_finish(0);return;
    }
    item.out=f;lib.job=LJ_MOVE;
}
static int lib_delete(void){
    if(!item_current())return 0;
    lib_pv_stop();lib_pv_service();
    if(item.src==SRC_LOOPS)return lp_remove(item.idx);
    if(item.src==SRC_TAPES){
        if(rs_menu||rs_mode||!lib.sel||item.idx<1||item.idx>=LIB_MAX)return 0;
        snap_name(item.idx);
        if(op1_file_unlink(snap_path)<0)return 0;
        snap_label(item.idx,"");snap_scan(0);op1_screen_redraw();return 1;
    }
    if(item.src==SRC_RECORD){
        if(op1_file_unlink(item.old)<0)return 0;
        rec_refresh(0);return 1;
    }
    char p[64],key[16];lib_path(p,item.idx);
    if(op1_file_unlink(p)<0)return 0;
    lib_key(key,item.idx);op1_setting_set_str(LIB_FEATURE,key,"");
    lib_refresh();return 1;
}
static void lib_ren_done(const char *text,int ok){
    if(lib.page!=LP_RENAME&&lib.page!=LP_GRID)return;
    lib.page=LP_LIST;op1_screen_redraw();
    if(!ok||!item_current()||!text||!*text)return;
    if(blen(text)>LIB_NAME){op1_toast("name too long");return;}
    lib_cat(lib_nm,text);
    if(!lib_trim(lib_nm)||same_name(lib_nm,lib.e[lib.sel].name))return;
    if(item.src==SRC_TAPES){
        if(item.idx<1||item.idx>8||lib_nm[0]==' '||blen(lib_nm)>10){op1_toast("check name");return;}
        snap_label(item.idx,lib_nm);
        op1_toast(same_name(snap_names[item.idx],lib_nm)?"renamed":"not renamed");return;
    }
    if(item.src==SRC_LOOPS){
        if(lib_taken(lib_nm,item.idx)){op1_toast("name taken");return;}
        char key[16];lp_key(key,item.idx);op1_setting_set_str(LIB_FEATURE,key,lib_nm);
        lib_cat(lib.e[lib.sel].name,lib_nm);op1_toast("renamed");return;
    }
    if(item.src==SRC_RECORD){rec_move_start();return;}
    if(lib_taken(lib_nm,item.idx)){op1_toast("name taken");return;}
    char key[16];lib_key(key,item.idx);op1_setting_set_str(LIB_FEATURE,key,lib_nm);
    lib_refresh();op1_toast("renamed");
}
static int32_t acc[4];
static void rename_start(void){
    if(!item_current()||lib.page!=LP_LIST)return;
    lib_pv_service();
    lib_cat(lib_edit_name,lib.e[lib.sel].name);
    int k=blen(lib_edit_name);lib_ren_cursor=k?k-1:0;
    for(int i=0;i<4;i++)acc[i]=0;
    if(item.src==SRC_TAPES||op1_setting_value("naming","style")==1){
        lib.page=LP_RENAME;op1_edit_owns_turns(1);
    }else{
        lib.page=LP_GRID;
        if(!lib_name_open("RENAME",lib_edit_name,lib_ren_done))lib.page=LP_LIST;
    }
    op1_screen_redraw();
}
static void rename_cancel(void){
    if(lib.page==LP_RENAME)op1_edit_owns_turns(0);
    if(lib.page==LP_GRID)op1_text_entry_close(0);
    lib.page=LP_LIST;op1_screen_redraw();
}
/* A short red click exits. Release during the clock cancels. */
static volatile uint32_t red_at;
static volatile uint8_t red_down,delete_held;
static uint8_t delete_popup;
static void delete_stop(void){red_down=delete_held=0;}
static void red_press(void){
    red_at=CYCLES();delete_held=item_pick();red_down=1;
}
static void red_release(void){
    if(red_down&&CYCLES()-red_at<160000000u&&lib.on&&lib.page==LP_LIST&&!lib.cmd&&!lib.job)
        lib.cmd=LC_CLOSE;
    delete_stop();
}
static void delete_service(void){
    if(!lib.on||lib.page!=LP_LIST||lib.job||lib.cmd||lib.dropping||
       (delete_held&&!item_current()))delete_stop();
    uint32_t elapsed=CYCLES()-red_at;
    if(!red_down||!delete_held||elapsed<160000000u){
        if(delete_popup){op1_save_clock_show(0,-1,-1);delete_popup=0;}
        return;
    }
    op1_save_clock_word("DELETING");
    if(elapsed<800000000u){
        delete_popup=1;
        op1_save_clock_show(0,-1,320-(int)((elapsed-160000000u)/2000000u));
        return;
    }
    delete_popup=0;
    if(!delete_held||!red_down){op1_save_clock_show(0,-1,-1);return;}
    delete_stop();
    op1_save_clock_show(0,-1,lib_delete()?-2:-3);
}

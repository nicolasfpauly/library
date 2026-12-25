#include <sqlite3.h>
#include "../../kennel/kn_fxpre.c"
static sqlite3 *db;
int kn_pt_query(const char*q,row_cb cb,void*arg){return sqlite3_exec(db,q,cb,arg,0);}
int kn_pk_type_here(int k,const char*t){return k>=KN_PK_SEQS&&(!strcmp(t,"endless")||!strcmp(t,"finger"));}
static void combined(void){
 assert(!sqlite3_open(":memory:",&db));
 kn_fac_host_off=1;
 for(int k=0;k<KN_PK_N;k++)assert(tbl_ok(k));
 char f[2048]="F1;0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1;";
 memset(f+strlen(f),'F',1792);
 const char *t[2]={"endless","finger"},*v[2]={"E1;1,0,0,0,0;1:64/x/2:80;",f};
 for(int k=2;k<=3;k++)for(int j=0;j<2;j++){
   assert(!kn_pk_add(k,t[j],"test",v[j],0));
   assert(!kn_pk_rename(k,kn_pk_lookup(k,t[j],"test"),"named"));
 }
 unavailable=0;writable=1;memset(image+512+4,0,sizeof image-516);
 assert(!kn_fxp_disk(0,&kn_img_dev));
 assert(kn_pkdisk_stats[0]==4);
 assert(!kn_fat_mount(&iv,&kn_img_dev));
 assert(!kn_fat_open(&iv,"/recording/261223220305.wav",&inf));kn_fat_close(&iv,&inf);
 assert(!kn_fat_open(&iv,"/seq/synth/endless/named.json",&inf));kn_fat_close(&iv,&inf);
 assert(!kn_fat_open(&iv,"/seq/drum/finger/named.json",&inf));kn_fat_close(&iv,&inf);
 writable=0;
 assert(kn_fxp_disk(1,&kn_img_dev));
 for(int k=2;k<=3;k++)for(int j=0;j<2;j++){
    char val[8192];int id=kn_pk_lookup(k,t[j],"named");
    assert(id>=0&&kn_pk_val(k,id,val,sizeof val)==strlen(v[j])&&!memcmp(v[j],val,strlen(v[j])));
 }
 sqlite3_close(db);
 puts("PASS: SQLite save and rename, 4 patterns survive shared DISK export/import with Recording.");
}
void kn_log_line(const char *who,const char *msg){fprintf(stderr,"%s %s\n",who,msg);}

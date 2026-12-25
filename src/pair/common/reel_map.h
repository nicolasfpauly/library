/* REEL 4.7. Logical slots point to immutable audio during a USB transaction.
   Two alternating, checksummed directories. Legacy bank is the initial map.
   Only the inactive directory is written. Never use host names as flash paths. */
typedef struct {
 uint32_t magic,seq;
 uint8_t id[9];
 char title[9][11];
 uint32_t crc;
} rm_index;
static rm_index rm_live,rm_next,rm_tmp;
static const char *rm_file(int side){return side?SNAP_DIR "/bankB.idx":SNAP_DIR "/bankA.idx";}
static void rm_copy(void *to,const void *from,int n){
 uint8_t*d=to;const uint8_t*s=from;while(n--)*d++=*s++;
}
static int rm_read(int side,rm_index *m){
 int f=op1_file_open(rm_file(side),OP1_FILE_READ);
 if(f<0)return 0;
 int ok=op1_file_read(f,m,sizeof *m)==sizeof *m;
 if(op1_file_close(f)<0||!ok||m->magic!=0x374d5242u||!m->seq||(m->seq&1)!=side||
    m->crc!=~snap_sum(~0u,m,sizeof *m-4))return -1;
 for(int i=1;i<=8;i++){
  int id=m->id[i];
  if(id<1||id>16||m->title[i][10])return -1;
  for(int j=1;j<i;j++)if(m->id[j]==id)return -1;
 }
 return 1;
}
static int rm_load(void){
 int a=rm_read(0,&rm_live),b=rm_read(1,&rm_tmp);
 if(b==1&&(a!=1||rm_tmp.seq>rm_live.seq))rm_copy(&rm_live,&rm_tmp,sizeof rm_live);
 else if(a!=1){
  if(a<0||b<0)return 0;
  rm_live.magic=0x374d5242u;rm_live.seq=0;
  for(int i=1;i<=8;i++){
   rm_live.id[i]=i;char key[]="reel.0";key[5]='0'+i;
   rm_live.title[i][0]=0;
   op1_setting_get_str("tapeedit",key,rm_live.title[i],11);
   rm_live.title[i][10]=0;
  }
 }
 return 1;
}
static void rm_path(char*p,int id){
 char*q=xcat(p,id<=8?SNAP_DIR "/tape0":SNAP_DIR "/bank0");
 *q++='0'+(id<=8?id:id-8);xcat(q,".snp");
}
static int rm_commit(void){
 rm_next.seq=rm_live.seq+1;if(!rm_next.seq)return 0;
 rm_next.crc=~snap_sum(~0u,&rm_next,sizeof rm_next-4);
 int side=rm_next.seq&1;
 int f=op1_file_open(rm_file(side),OP1_FILE_RDWR|OP1_FILE_CREATE);
 if(f<0)return 0;
 int ok=op1_file_write(f,&rm_next,sizeof rm_next)==sizeof rm_next;
 if(op1_file_close(f)<0||!ok||rm_read(side,&rm_tmp)!=1||rm_tmp.seq!=rm_next.seq||rm_tmp.crc!=rm_next.crc)return 0;
 rm_copy(&rm_live,&rm_tmp,sizeof rm_live);
 return 1;
}
static int rm_in(const rm_index*m,int id){
 for(int i=1;i<=8;i++)if(m->id[i]==id)return 1;
 return 0;
}

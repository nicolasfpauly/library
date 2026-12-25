/* GPL-3.0-or-later with the OP-1 firmware permission. See LICENSE and NOTICE.
 * Additive exchange. No deletion inferred from missing USB files. */
static char *xcat(char *p,const char*s){while(*s)*p++=*s++;*p=0;return p;}
static char *xkey(char*p,const char*s,int i){
 p=xcat(p,s);if(i>9)*p++='0'+i/10;*p++='0'+i%10;*p=0;return p;
}
static void xpath(char*p,int i){xcat(xkey(p,PRIVATE_ROOT "/cliplib/",i),".raw");}
static int xsafe(const char*p,int n){
 if(!n||*p=='.')return 0;
 for(int i=0;i<n;i++){int c=p[i];
  if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c==' '||c=='.'))return 0;}
 return 1;
}
static void clips_read(const kn_fat_dev_t*dev){
 static kn_fat_dir_t dir;
 static kn_fat_ent_t e;
 if(kn_fat_mount(&iv,dev)||kn_fat_opendir(&iv,"/clips",&dir))return;
 clips_ready=1;
 op1_file_mkdir(PRIVATE_ROOT "/cliplib");
 for(int count=0;count<256&&kn_fat_readdir(&iv,&dir,&e)>0;count++){
  if(e.attr&22||e.name[0]=='.')continue;
  int n=0;while(e.name[n])n++;
  int m=suffix_audio(e.name,n);if(!m)continue;
  if(m>14||!xsafe(e.name,m)){refused++;continue;}
  char k[16],nm[16],dst[44],srcpath[32];int slot=0,dup=0;
  for(int i=1;i<=64;i++){
   xkey(k,"clip.",i);
   if(op1_setting_get_str("tapeedit",k,nm,sizeof nm)>0){
    int j=0;while(j<m&&nm[j]&&(nm[j]|32)==(e.name[j]|32))j++;
    if(j==m&&!nm[j]){dup=1;break;}
   }else if(!slot){
    xpath(dst,i);int f=op1_file_open(dst,OP1_FILE_READ);
    if(f<0)slot=i;else op1_file_close(f);
   }
  }
  if(dup){existing++;continue;}
  xcat(xcat(srcpath,"/clips/"),e.name);
  if(!slot||kn_fat_open(&iv,srcpath,&inf)){refused++;continue;}
  int ok=decode(dst);kn_fat_close(&iv,&inf);
  if(!ok){refused++;continue;}
  for(int i=0;i<m;i++)nm[i]=e.name[i];
  nm[m]=0;xkey(k,"clip.",slot);op1_setting_set_str("tapeedit",k,nm);
  int seq=op1_setting_get("tapeedit","addseq",0);
  if(seq<0||seq>=2147483646)seq=0;
  op1_setting_set("tapeedit","addseq",++seq);
  xkey(k,"added.",slot);op1_setting_set("tapeedit",k,seq);added++;
 }
}
#ifdef EXCHANGE_OUT
static void xwav(const char*raw,const char*wav){
 int f=op1_file_open(raw,OP1_FILE_READ);if(f<0)return;
 int n=op1_file_seek(f,0,2);
 if(n<4||n>7938000||(n&1)||op1_file_seek(f,0,0)!=0||
    op1_flash_free()<(20u<<20)+(unsigned)n||kn_fat_create(&iv,wav,&inf)){op1_file_close(f);return;}
 static uint8_t h[44]={'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
  1,0,1,0,68,172,0,0,136,88,1,0,2,0,16,0,'d','a','t','a'};
 for(int i=0;i<4;i++){h[4+i]=(n+36)>>(8*i);h[40+i]=n>>(8*i);}
 int ok=kn_fat_write(&iv,&inf,h,44)==44;
 while(ok&&n){int b=n>3072?3072:n;ok=op1_file_read(f,ib,b)==b&&kn_fat_write(&iv,&inf,ib,b)==b;n-=b;}
 op1_file_close(f);if(kn_fat_close(&iv,&inf)||!ok)kn_fat_delete(&iv,wav);
}
#ifndef OP1_HOST
#include "audio_dir.h"
#endif
static void export_takes(char *raw,char *wav){
 void *d=BOPEN(PRIVATE_ROOT RECBOX);
 if(!d)return;
 for(int i=0;i<4096;i++){
    int t,z;const char*s=BNEXT(d,&t,&z);
    if(!s)break;
    if(t!=1)continue;
    int n=0;while(n<48&&s[n])n++;
    if(n>=48||n<=4||!xsafe(s,n)||s[n-4]!='.'||(s[n-3]|32)!='r'||(s[n-2]|32)!='a'||(s[n-1]|32)!='w')continue;
    xcat(xcat(raw,PRIVATE_ROOT RECBOX "/"),s);
    char *end=xcat(xcat(wav,RECBOX "/"),s);
    xcat(end-4,".wav");xwav(raw,wav);
 }
 BCLOSE(d);
}
static void exchange_out(const kn_fat_dev_t*dev){
 if(kn_fat_mount(&iv,dev))return;
 kn_fat_mkdir(&iv,"/clips");kn_fat_mkdir(&iv,INBOX);kn_fat_mkdir(&iv,RECBOX);kn_fat_flush(&iv);
 static char raw[128],wav[128],names[64][54];
 for(int i=1;i<=64;i++){
  char k[16],nm[16];xkey(k,"clip.",i);
  int n=op1_setting_get_str("tapeedit",k,nm,sizeof nm);
  if(n<=0||n>14||!xsafe(nm,n))continue;
  xpath(raw,i);xcat(xcat(xcat(wav,"/clips/"),nm),".wav");xwav(raw,wav);
 }
 export_takes(raw,wav);
 int depth=0,ends[9],at[9];ends[0]=8;at[0]=0;
 xcat(raw,PRIVATE_ROOT INBOX);
 for(int budget=0;budget<2048;budget++){
  int pos=ends[depth];raw[pos+12]=0;
  int n=op1_file_list(raw,*names,54,64);
  if(at[depth]>=n){if(!depth)break;depth--;continue;}
  char*s=names[at[depth]++];int l=0;while(s[l])l++;
  if(pos+l+13>=124||!xsafe(s,l))continue;
  raw[pos+12]='/';xcat(raw+pos+13,s);xcat(wav,raw+12);
  if(l>4&&s[l-4]=='.'&&s[l-3]=='r'&&s[l-2]=='a'&&s[l-1]=='w'){
   xcat(wav+pos+l-3,".wav");xwav(raw,wav);
  }else if(depth<8&&op1_file_list(raw,*names,54,1)){
   kn_fat_mkdir(&iv,wav);ends[++depth]=pos+l+1;at[depth]=0;
  }
 }
 kn_fat_flush(&iv);
}
#endif

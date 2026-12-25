/* GPL-3.0-or-later with the OP-1 firmware permission. See LICENSE and NOTICE.
 * DISK is an exchange image. Read /library and /recording on detach, before FAT cleanup.
 * Persist only decoded audio, never pass a FAT path to a preset service. */
#include "../../kennel/kn_fat.h"
extern const kn_fat_dev_t kn_img_dev;
#define INBOX "/library"
#define RECBOX "/recording"
#define PRIVATE_ROOT "/yaffs2/user"
static kn_fat_t iv;
static kn_fat_file_t inf;
static uint8_t ib[3072];
static int16_t ob[1024];
static int added,refused,existing,inbox_ready,clips_ready,record_ready;
static uint32_t num(const uint8_t *p,int n,int le){
 uint32_t v=0;
 for(int i=0;i<n;i++)v=v*256+p[le?n-1-i:i];
 return v;
}
static int tag4(const uint8_t*p,const char*s){
 for(int i=0;i<4;i++)if(p[i]!=s[i])return 0;
 return 1;
}
static int take(unsigned n){return kn_fat_read(&iv,&inf,ib,n)==(int)n;}
static int skip_bytes(uint32_t n){
 while(n){unsigned m=n>sizeof ib?sizeof ib:n;if(!take(m))return 0;n-=m;}
 return 1;
}
static int decode(const char *destination){
 if(!take(12))return 0;
 int wav=tag4(ib,"RIFF")&&tag4(ib+8,"WAVE"),aifc=tag4(ib+8,"AIFC");
 if(!wav&&!(tag4(ib,"FORM")&&(aifc||tag4(ib+8,"AIFF"))))return 0;
 uint32_t limit=num(ib+4,4,wav);
 if(limit<4||limit>inf.size-8)return 0;
 limit+=8;
 int channels=0,bits=0,le=wav;
 uint32_t hz=0,frames=0,bytes=0;
 for(int i=0;i<128&&inf.pos<=limit-8;i++){
  if(!take(8))return 0;
  uint32_t size=num(ib+4,4,wav),used=0;
  if(size>limit-inf.pos)return 0;
  if(wav&&tag4(ib,"fmt ")){
   if(size<16||!take(16)||num(ib,2,1)!=1)return 0;
   channels=num(ib+2,2,1);hz=num(ib+4,4,1);bits=num(ib+14,2,1);
   if(num(ib+12,2,1)!=channels*(unsigned)(bits/8))return 0;
   used=16;
  }else if(!wav&&tag4(ib,"COMM")){
   used=aifc?22:18;
   if(size<used||!take(used))return 0;
   channels=num(ib,2,0);frames=num(ib+2,4,0);bits=num(ib+6,2,0);
   int exp=(int)num(ib+8,2,0)-16383;
   if(exp<12||exp>17||!(ib[10]&128))return 0;
   hz=num(ib+10,4,0)>>(31-exp);
   le=aifc&&tag4(ib+18,"sowt");
   if(aifc&&!le&&!tag4(ib+18,"NONE")&&!tag4(ib+18,"twos"))return 0;
  }else if(wav&&tag4(ib,"data")){bytes=size;break;}
  else if(!wav&&tag4(ib,"SSND")){
   if(size<8||!take(8))return 0;
   uint32_t off=num(ib,4,0);
   if(off>size-8||!skip_bytes(off))return 0;
   bytes=size-8-off;break;
  }
  if(!skip_bytes(size-used+(size&1)))return 0;
 }
 if((channels!=1&&channels!=2)||(bits!=16&&bits!=24&&bits!=32)||hz<8000||hz>96000)return 0;
 int width=bits/8,stride=channels*width;
 if(wav){if(bytes%stride)return 0;frames=bytes/stride;}
 if(frames<2||frames>90*hz||frames>bytes/stride)return 0;
 uint32_t total=(uint32_t)((uint64_t)frames*44100/hz);
 if(total<2||op1_flash_free()<(16u<<20)+total*2)return 0;
 int fd=op1_file_open(destination,OP1_FILE_WRITE|OP1_FILE_CREATE);
 if(fd<0)return 0;
 int prev=0,phase=0,k=0,ok=1;
 uint32_t done=0;
 // Interpolate between consecutive mono frames, carrying phase across blocks.
 for(uint32_t j=0;j<=frames&&ok;j++){
  int v=prev;
  if(j<frames){
   unsigned cap=sizeof ib/stride,at=j%cap;
   if(!at&&!take((frames-j<cap?frames-j:cap)*stride)){ok=0;break;}
   const uint8_t *p=ib+at*stride+(le?width-2:0);
   v=(int16_t)num(p,2,le);
   if(channels==2)v=(v+(int16_t)num(p+width,2,le))/2;
  }
  if(j){
   while(phase<44100&&done<total){
    ob[k++]=prev+(((v-prev)*(phase>>1))/22050);
    phase+=hz;done++;
    if(k==1024||done==total){
     if(op1_file_write(fd,ob,2*k)!=2*k){ok=0;break;}
     k=0;
    }
   }
   phase-=44100;
  }
  prev=v;
 }
 if(op1_file_close(fd)<0||!ok||done!=total){op1_file_unlink(destination);return 0;}
 return 1;
}
static int suffix_audio(const char*s,int n){
 if(n<5)return 0;
 const char *ext=s+n-4;
 if(*ext!='.'&&n>5&&(s[n-1]|32)=='f')ext--;
 return *ext=='.'&&(((ext[1]|32)=='a'&&(ext[2]|32)=='i'&&(ext[3]|32)=='f')||
   (ext==s+n-4&&(ext[1]|32)=='w'&&(ext[2]|32)=='a'&&(ext[3]|32)=='v'))?(int)(ext-s):0;
}
static void read_audio_dir(const kn_fat_dev_t *dev,int recording){
 static kn_fat_dir_t dirs[9];
 static char path[128],dest[128];
 static kn_fat_ent_t entry;
 int ends[9],depth=0;
 const char *root=recording?RECBOX:INBOX;
 if(kn_fat_mount(&iv,dev)||kn_fat_opendir(&iv,root,&dirs[0]))return;
 if(recording)record_ready=1;else inbox_ready=1;
 op1_file_mkdir(recording?PRIVATE_ROOT RECBOX:PRIVATE_ROOT INBOX);
 int len=0;while(root[len]){path[len]=root[len];len++;}
 ends[0]=len;
 for(int budget=0;budget<2048;budget++){
  int r=kn_fat_readdir(&iv,&dirs[depth],&entry);
  if(r<0){refused++;return;}
  if(!r){if(!depth)return;depth--;continue;}
  const char *s=entry.name;
  if(*s=='.'||(entry.attr&6))continue;
  int n=0,bad=0;
  for(;s[n];n++){
   char c=s[n];
   if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c==' '||c=='_'||c=='-'||c=='.'))bad=1;
  }
  int folderEntry=entry.attr&16,stem=folderEntry?n:suffix_audio(s,n);
  if(!stem)continue;
  int pos=ends[depth],end=pos+1+n;
  if(bad||n>47||end+12>=120){refused++;continue;}
  path[pos]='/';
  for(int i=0;i<=n;i++)path[pos+1+i]=s[i];
  for(int i=0;i<12;i++)dest[i]=PRIVATE_ROOT[i];
  for(int i=0;i<=end;i++)dest[12+i]=path[i];
  if(folderEntry){
   if(recording)continue; /* Recording is flat. */
   if(depth==8||kn_fat_opendir(&iv,path,&dirs[depth+1])){refused++;continue;}
   op1_file_mkdir(dest);ends[++depth]=end;continue;
  }
  for(int i=0;i<5;i++)dest[12+pos+1+stem+i]=".raw"[i];
  int fd=op1_file_open(dest,OP1_FILE_READ);
  if(fd>=0){op1_file_close(fd);existing++;continue;}
  if(kn_fat_open(&iv,path,&inf)){refused++;continue;}
  if(decode(dest))added++;else refused++;
  kn_fat_close(&iv,&inf);
 }
 refused++;
}

static void inbox_read(const kn_fat_dev_t *dev){
 added=refused=existing=0;
 inbox_ready=record_ready=0;
 read_audio_dir(dev,0);
 read_audio_dir(dev,1);
}

/* NFP REEL 4.7 USB bank mirror. */
#include "reel_format.h"
#define RX_DIR "/reel"
#define RX_MAX 8
typedef char rx_size_check[(sizeof(snap_header)==4280&&sizeof(snap_tail)==8)?1:-1];
static snap_header rx_head;
static snap_tail rx_end;
static uint32_t rx_sizes[9],rx_crcs[9];
static int reel_added,reel_refused,reel_low,reel_last;
enum { RX_NONE,RX_WAIT,RX_MOUNT,RX_FOLDER,RX_EMPTY,RX_BAD,RX_OPEN,RX_FULL,RX_SPACE,RX_CREATE,RX_WRITE,RX_VERIFY,RX_DUP,RX_OK,RX_PART,RX_SUBDIR,RX_EXT,RX_ATTR,RX_CONFLICT,RX_TITLE,RX_META,RX_COUNT };
static int rx_error,rx_seen;
static int rx_status(void){
 int f=op1_file_open(SNAP_DIR "/usb47.dat",OP1_FILE_READ);
 if(f<0)return RX_NONE;
 uint32_t v=0;int n=op1_file_read(f,&v,4);op1_file_close(f);
 return n==4&&(v>>8)==0x525847&&(v&255)<RX_COUNT?(int)(v&255):RX_NONE;
}
static void rx_store(int s){
 if(op1_flash_free()<(8u<<20))return;
 op1_file_mkdir(SNAP_DIR);
 int f=op1_file_open(SNAP_DIR "/usb47.dat",OP1_FILE_RDWR|OP1_FILE_CREATE);
 if(f<0)return;
 uint32_t v=0x52584700u+s;
 op1_file_write(f,&v,4);op1_file_close(f);
}
static const char*rx_message(int s){
 switch(s){
 case RX_CONFLICT:return "reel slot clash";
 case RX_TITLE:return "name 1-10 chars";
 case RX_META:return "metadata only";
 case RX_ATTR:return "check hidden";
 case RX_SUBDIR:return "reel subfolder";
 case RX_EXT:return "reel extension";
 case RX_WAIT:return "reel pending";
 case RX_MOUNT:return "reel disk error";
 case RX_FOLDER:return "no reel folder";
 case RX_EMPTY:return "no reel files";
 case RX_BAD:return "reel format/crc";
 case RX_OPEN:return "reel read error";
 case RX_FULL:return "reel slots full";
 case RX_SPACE:return "reel low space";
 case RX_CREATE:return "reel create fail";
 case RX_WRITE:return "reel write fail";
 case RX_VERIFY:return "reel verify fail";
 case RX_DUP:return "reel unchanged";
 case RX_OK:return "reel synced";
 case RX_PART:return "sync blocked";
 default:return "no reel session";
 }
}
#include "reel_map.h"
static int rx_valid(const snap_header*h,uint32_t size){
 if(h->magic!=SNAP_MAGIC||h->rate!=44100||!h->frames||h->frames>4u*0xf23fa0||
    h->bytes!=sizeof *h+2u*h->frames||size!=h->bytes+sizeof(snap_tail)||
    !h->end||h->end>0xf23fa0||h->marks<0||h->marks>32||
    h->lo<0||h->lo>h->hi||h->hi>0xf23fa0||h->loop<0||h->loop>1)return 0;
 int i=0,frames=0,end=0;
 for(int t=0;t<4;t++){
  int k=h->count[t],last=0;
  if(k<0||k>512-i)return 0;
  while(k--){
   const op1_tape_clip*c=&h->clip[i++];
   if(c->start<last||c->stop<=c->start||c->stop>0xf23fa0||c->stop-c->start<0xdc8)return 0;
   frames+=c->stop-c->start;last=c->stop;
  }
  if(last>end)end=last;
 }
 for(int j=0;j<h->marks;j++)
  if(h->mark[j]<0||h->mark[j]>0xf23fa0||(j&&h->mark[j]<=h->mark[j-1]))return 0;
 return (unsigned)frames==h->frames&&(unsigned)end==h->end;
}

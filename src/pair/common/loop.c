/* GPL-3.0-or-later with the OP-1 firmware permission. See LICENSE and NOTICE. */
/* Loop Tools. Positions are mono source frames, rate Q16. File access
 * only in the service thread. The metronome is never printed to disk. */
enum { BRAKE_FRAMES=11025 };
static volatile int braking;
static struct {
 int rate,rawrate,level,fi,fo,reverse,loop,stretch,metro,beat,clock,phase;
 int duration,rest,error;
 int slide_pos,slide_last,slide_length;
 int focus,raw[2],snap,cache[2],recent;
 volatile int wind,blue,tail,held;
 int acc,zoom,positioned,resume,grid;
 unsigned flash;
 uint32_t speed_at;
 int speed_alpha;
} lt;
// Only a quick gesture coasts. Preserve precision for isolated detents.
// All times are unsigned 400 MHz cycle differences, including wraparound.
static struct { int lane,dir,burst,pending,part; uint32_t last; } coast;
static void lt_coast_cancel(void){
 coast.pending=coast.burst=coast.part=0;coast.lane=-1;
}
static void lt_release(void){
 lt_coast_cancel();lt.tail=lt.held=0;
 lt.wind=lt.blue=lt.acc=lt.positioned=lt.resume=0;
 braking=0;te.scrub=0;
}
static void lt_reset(void){
 lt_release();lt.grid=lt.zoom=0;lt.slide_length=0;
 braking=0;te_stop_key();
 te.last=0;te.s0=0;te.s1=te.a1;te.head=te.hfrac=0;te.gain_db2=0;
 lt.duration=lt.rest=lt.error=0;lt.rate=lt.rawrate=65536;lt.level=32768;lt.loop=1;
 lt.raw[0]=0;lt.raw[1]=te.a1;lt.beat=22050;
 lt.fi=lt.fo=lt.clock=lt.reverse=lt.stretch=lt.metro=lt.phase=lt.focus=0;
 lt.speed_alpha=0;lt.flash=0;lt.cache[0]=lt.cache[1]=-1;
}
static int lt_length(void){
 if(lt.duration)return lt.duration;
 return (int)((((int64_t)(te.s1-te.s0)<<16)+lt.rate/2)/lt.rate);
}
static int lt_distance(int x){return x<0?-x:x;}
static void lt_pulse(int s){lt.snap=s;lt.flash=CYCLES()|1;}
static void lt_bounds(void){
 lt.duration=lt.rest=lt.error=0;
 int len=te.s1-te.s0;
 lt.fi=clampi(lt.fi,0,len);lt.fo=clampi(lt.fo,0,len-lt.fi);
 if(te.play==1&&(te.head<te.s0||te.head>=te.s1))te.head=lt.reverse?te.s1-1:te.s0;
}
static int lt_grid_step(void){
 int beat=(int)(((int64_t)lt.beat*lt.rate+32768)>>16);
 return lt.grid==3?beat*4:(beat+(1<<lt.grid)/2)>>lt.grid;
}
static void lt_trim(int end,int d,int exact){
 lt.slide_length=0;
 int min=te.a1<64?1:64;
 int lo=end?te.s0+min:0,hi=end?te.a1:te.s1-min;
 if(lt.focus!=end+1)lt.raw[end]=end?te.s1:te.s0;
 int s=lt.raw[end]=clampi(exact?te.head:lt.raw[end]+d,lo,hi);
 int closest=s,best=clampi(lt.rate>>6,260,1800);
 if(!exact){
  int origin=end?te.s0:te.s1;
  int step=lt_grid_step();
  int n=(lt_distance(s-origin)+step/2)/step;
  int grid=origin+(end?1:-1)*n*step;
  for(int k=-1;k<te.non;k++){
   int q=k<0?grid:te.on[k],dist=lt_distance(q-s);
   if(q>=lo&&q<=hi&&dist<best){closest=q;best=dist;}
  }
  if(best<clampi(lt.rate>>6,260,1800)&&closest!=(end?te.s1:te.s0))lt_pulse(closest);
 }
 if(end)te.s1=closest;else te.s0=closest;
 lt.focus=exact?0:end+1;lt_bounds();
}
static void lt_speed(int d){
 int x=lt.rawrate=clampi(lt.rawrate+d*512,16384,262144);
 int len=te.s1-te.s0,beats=(int)((((int64_t)len<<16)/x+lt.beat/2)/lt.beat);
 int target=beats?(int)(((int64_t)len<<16)/(beats*lt.beat)):0;
 int best=750,rate=x;
 for(int k=0;k<6;k++){
  int q=k?16384<<(k-1):target,dist=lt_distance(q-x);
  if(q>=16384&&q<=262144&&dist<best){best=dist;rate=q;}
 }
 if(rate!=lt.rate&&best<750)lt_pulse(te.s1);
 lt.duration=lt.rest=lt.error=0;
 if(rate==target&&target>=16384&&target<=262144){
  lt.duration=beats*lt.beat;
  lt.rest=(int)(((int64_t)len<<16)-(int64_t)rate*lt.duration);
 }
 lt.rate=rate;
}
// Slide both endpoints as a rigid pair. Retain the unsnapped encoder
// position so another detent can carry the pair past a magnetic target.
static void lt_slide(int delta){
 int len=te.s1-te.s0,limit=te.a1-len;
 if(!limit||!delta)return;
 if(lt.slide_length!=len||lt.slide_last!=te.s0)lt.slide_pos=te.s0;
 int raw=lt.slide_pos=clampi(lt.slide_pos+delta,0,limit);
 int step=lt_grid_step();
 int best=clampi(lt.rate>>6,260,1800),start=raw,snap=-1;
 for(int edge=0;edge<=1&&raw>0&&raw<limit;edge++){
  int offset=edge?len:0,anchor=raw+offset;
  int grid=((anchor+step/2)/step)*step;
  for(int j=0;j<=te.non;j++){
   int target=j==te.non?grid:te.on[j],candidate=target-offset;
   int distance=lt_distance(candidate-raw);
   if(candidate<0||candidate>limit||distance>=best)continue;
   best=distance;start=candidate;snap=target;
  }
 }
 int move=start-te.s0;
 te.s0=start;te.s1=start+len;
 te.head=clampi(te.head+move,0,te.a1-1);
 lt.raw[0]=start;lt.raw[1]=te.s1;lt.focus=0;
 lt.slide_last=start;lt.slide_length=len;
 if(move&&snap>=0)lt_pulse(snap);
}
static void lt_turn(int k,int d,int sh){
 d=clampi(d,-64,64);
 int step=clampi(lt.rate>>8,64,1024),len=te.s1-te.s0;
 if(sh){
  if(k==0||k==3)lt_trim(k==3,d*step,0);
  else if(k==1)lt.fi=clampi(lt.fi+d*step,0,len-lt.fo);
  else lt.fo=clampi(lt.fo-d*step,0,len-lt.fi);
 }else if(k==1){
  lt_slide(d*step*4);
 }else if(k==2)lt_speed(d);
 else if(k==3){
  te.gain_db2=clampi(te.gain_db2+d,-48,12);
  lt.level=gain_q16(te.gain_db2)/2;
 }
}
static int lt_turn_once(int k,int d,int sh){
 unsigned before=lt.flash;
 int a=te.s0,b=te.s1,rate=lt.rate;
 lt_turn(k,d,sh);
 if(lt.flash&&lt.flash!=before)return 1;
 // Never push through a magnet under inertia alone.
 if(sh&&(k==0||k==3))return (k==0?te.s0==a:te.s1==b)||lt.raw[k==3]!=(k==0?te.s0:te.s1);
 if(!sh&&k==1)return a==te.s0||lt.slide_pos!=te.s0;
 if(!sh&&k==2)return rate==lt.rate||lt.rawrate!=lt.rate;
 return 0;
}
// Physical speed turns alone arm the label. Unsigned subtraction handles wrap.
static void speed_tick(void){
 if(!lt.speed_alpha)return;
 uint32_t dt=CYCLES()-lt.speed_at;
 int alpha=dt<300000000u?15:dt>=360000000u?0:15-(int)((dt-300000000u)/4000000u);
 if(alpha!=lt.speed_alpha){lt.speed_alpha=alpha;op1_screen_redraw();}
}
static void lt_encoder(int k,int delta,int sh){
 if(!delta)return;
 int dir=delta>0?1:-1,lane=k+4*!!sh;
 uint32_t now=CYCLES();
 if(coast.lane!=lane||coast.dir!=dir||now-coast.last>26000000u){
  lt_coast_cancel();coast.lane=lane;coast.dir=dir;
 }
 coast.last=now;coast.part+=delta;
 int steps=coast.part/1024;coast.part-=steps*1024;
 if(!steps)return;
 if(k==2&&!sh){lt.speed_at=now;lt.speed_alpha=15;op1_screen_redraw();}
 int caught=lt_turn_once(k,steps,sh);
 coast.burst=caught?0:clampi(coast.burst+lt_distance(steps),0,10);
 coast.pending=coast.burst<3?0:clampi(coast.burst/2,1,(!sh&&k==3)?2:4);
}
static void lt_coast_tick(void){
 if(!coast.pending)return;
 uint32_t now=CYCLES(),dt=now-coast.last;
 if(dt>80000000u){lt_coast_cancel();return;}
 if(dt<(uint32_t)(22000000-3000000*coast.pending))return;
 int k=coast.lane&3,sh=coast.lane>=4;
 coast.pending--;coast.burst=0;coast.last=now;
 if(lt_turn_once(k,coast.dir,sh))lt_coast_cancel();
 if(sh&&!shift_held)lt.focus=0;
 op1_screen_redraw();
}
/* Ease-in/out using a Q14 smoothstep. */
static int lt_env(int s){
 int x=s-te.s0,n=lt.fi;
 if(x>=n){x=te.s1-1-s;n=lt.fo;}
 if(s<te.s0||s>=te.s1)return 0;
 if(!n||x>=n)return 32768;
 if(x<=0)return 0;
 int q=(int)(((int64_t)x<<14)/n);
 return ((q*q>>14)*(49152-2*q))>>13;
}
static int lt_read(int s,int disk){
 s=clampi(s,te.s0,te.s1-1);
 if(!disk)return rd(s);
 int size=TE_STEP/2,base=s&~(size-1),slot=lt.recent;
 if(lt.cache[slot]!=base){
  slot^=1;
  if(lt.cache[slot]!=base){
   if(!te_io_read(EDIT_TRACK,base,te.ubuf+slot*size,size))return 0;
   lt.cache[slot]=base;
  }
  lt.recent=slot;
 }
 return te.ubuf[slot*size+s-base];
}
static int lt_interp(int s,int frac,int disk){
 int a=lt_read(s,disk);
 if(!frac)return a;
 return a+(((lt_read(s+1,disk)-a)*(frac>>1))>>15);
}
static int lt_sample(int s,int frac,int phase,int disk){
 int v;
 if(lt.stretch&&lt.rate!=65536){
  // Two overlapping 1024-frame grains, complementary triangular windows.
  int a=phase&511,delta=(65536-lt.rate)*(lt.reverse?-1:1);
  int u=frac+(a-512)*delta,w=frac+a*delta;
  int p=lt_interp(s+(u>>16),u&65535,disk);
  int q=lt_interp(s+(w>>16),w&65535,disk);
  v=(p*a+q*(512-a))>>9;
 }else v=lt_interp(s,frac,disk);
 v=(v*lt_env(clampi(s,te.s0,te.s1-1)))>>15;
 return (v*lt.level)>>15;
}
static int lt_render(int16_t *out,int start,int n){
 if(start==0)lt.cache[0]=lt.cache[1]=-1;
 for(int i=0;i<n;i++){
  int j=start+i;
  int64_t pos=(int64_t)j*lt.rate;
  if(lt.duration)pos+=(int64_t)j*lt.rest/lt.duration;
  if(lt.reverse)pos=((int64_t)(te.s1-te.s0-1)<<16)-pos;
  int v=lt_sample(te.s0+(int)(pos>>16),pos&65535,j,1);
  if(edit_failed)return 0;
  out[i]=clampi(v,-32768,32767);
 }
 return 1;
}
// Detents double or halve the visible time, never the playback rate.
static int lt_span(void){
 int span=clampi(te.a1,290,176400);
 for(int i=0;i<lt.zoom;i++)span=clampi(span/2,290,176400);
 for(int i=0;i>lt.zoom;i--)span=clampi(span*2,290,te.a1>290?te.a1:290);
 return span;
}
static void lt_blue(int delta){
 if(lt.blue){
  if((lt.acc<0&&delta>0)||(lt.acc>0&&delta<0))lt.acc=0;
  lt.acc+=delta;
  while(lt_distance(lt.acc)>=1024){
   int d=lt.acc>0?1:-1;lt.acc-=1024*d;
   if((d>0&&lt_span()>290)||(d<0&&lt_span()<te.a1))lt.zoom=clampi(lt.zoom+d,-6,10);
  }
  return;
 }
 if(te_busy()||!delta)return;
 braking=0;lt.focus=0;lt.wind=lt.tail=lt.resume=0;lt.positioned=1;
 if(te.play==1)te.play=2;
 int v=te.scrub;
 if((v>0&&delta<0)||(v<0&&delta>0))v=0;
 int scale=lt.zoom>0?clampi(lt.zoom,0,6):0;
 te.scrub=clampi(v+(delta*32)/(1<<scale),-524288,524288);
}
static void lt_arrow(int dir,int down,int shift){
 if(!down){
  if(lt.wind==dir){
   // Short taps stay accurate, a held shuttle glides further.
   int v=dir*clampi(lt.held*8192,8192,8*65536);
   lt.tail=1;te.scrub=v;lt.wind=0;
  }
  return;
 }
 if(!lt.wind&&!lt.tail)lt.resume=te.play==1;
 lt.tail=lt.held=0;
 te.play=2;te.scrub=0;te.hfrac=0;lt.focus=0;lt.positioned=1;braking=0;
 int step=shift?lt.beat*4:0;
 te.head=clampi(te.head+dir*step,0,te.a1-1);
 lt.wind=shift?0:dir;
 if(shift&&lt.resume&&te.head>=te.s0&&te.head<te.s1){te.play=1;lt.positioned=0;}
}
static void lt_shuttle(int16_t*l,int16_t*r){
 int dir=lt.wind,vel=te.scrub;
 if(dir&&lt.held<64)lt.held++;
 int speed=dir?dir*lt.held*8192:vel;
 int gain=dir?20000:lt.tail?clampi(lt_distance(vel)*2,0,20000):clampi(lt_distance(vel)*16,0,32767);
 for(int i=0;i<64;i++){
  int a=rd(te.head),b=rd(te.head+1);
  int v=a+(((b-a)*(int)(te.hfrac>>1))>>15);
  l[i]=r[i]=speed?(v*gain)>>15:0;
  int f=(int)te.hfrac+speed,next=te.head+(f>>16);
  if(next<0||next>=te.a1){
   te.head=clampi(next,0,te.a1-1);te.hfrac=0;speed=0;
  }else{te.head=next;te.hfrac=f&65535;}
 }
 // 64-frame blocks at 44.1 kHz. Stop at the edges without a DC tail.
 if(!dir&&te.scrub==vel){
  int next=lt.tail?(speed>0?speed-8192:speed<0?speed+8192:0):speed*31/32;
  te.scrub=lt_distance(next)<(lt.tail?512:128)?0:next;
  if(lt.tail&&!te.scrub){
   lt.tail=0;te.hfrac=0;
   if(lt.resume&&te.head>=te.s0&&te.head<te.s1){te.play=1;lt.positioned=0;}
   lt.resume=0;
  }
 }
}
static void lt_start(void){
 braking=0;te.scrub=0;lt.wind=lt.tail=lt.resume=0;
 if(!lt.positioned||te.head<te.s0||te.head>=te.s1)te.head=lt.reverse?te.s1-1:te.s0;
 lt.positioned=0;
 te.hfrac=lt.clock=lt.phase=lt.error=0;te.play=1;
}
static void lt_stop(void){
 lt.wind=lt.tail=lt.resume=lt.positioned=0;
 if(te.play==1&&!braking)braking=BRAKE_FRAMES;
 else {braking=0;te_stop_key();}
}
static void lt_block(int16_t *l,int16_t *r){
 for(int i=0;i<64;i++){
  int v=0;
  if(te.play==1){
   int n=te.s1-te.s0;
   if(te.head>=te.s1||te.head<te.s0){
    if(!lt.loop&&!braking){te_stop_key();for(;i<64;i++)l[i]=r[i]=0;return;}
    if(!lt.loop){if(--braking==0)te_stop_key();l[i]=r[i]=0;continue;}
    else te.head=te.s0+((te.head-te.s0)%n+n)%n;
    lt.phase=0;
   }
   int sub=lt.reverse?-(int)te.hfrac:(int)te.hfrac;
   int left=braking;
   int pos=te.head+(sub>>16);
   if(left){
    // The brake always changes pitch. Crossfade out of granular mode.
    int dry=lt_interp(pos,sub&65535,0);
    dry=((dry*lt_env(te.head))>>15)*lt.level>>15;
    if(lt.stretch&&left>BRAKE_FRAMES-256){
     int wet=lt_sample(pos,sub&65535,lt.phase,0);
     dry+=((wet-dry)*(left-BRAKE_FRAMES+256))>>8;
    }
    v=dry;
   }else v=lt_sample(pos,sub&65535,lt.phase,0);
   lt.phase=(lt.phase+1)&511;
   // Q15 approximation of remaining time, 32768/11025.
   int gain=(left*48696)>>14;
   int speed=left?((lt.rate>>2)*gain>>13):lt.rate;
   int p=(int)te.hfrac+speed;
   if(!left&&lt.duration){
    lt.error+=lt.rest;
    if(lt.error>=lt.duration){lt.error-=lt.duration;p++;}
   }
   te.hfrac=p&65535;te.head+=lt.reverse?-(p>>16):p>>16;
   int t=lt.clock;
   if(lt.metro&&!left){
    while(t>=lt.beat)t-=lt.beat;
    if(t<720)v+=((t/(lt.clock<lt.beat?13:20))&1?1:-1)*(720-t)*9;
   }
   if(++lt.clock>=4*lt.beat)lt.clock=0;
   if(left){
    v=(clampi(v,-32768,32767)*gain)>>15;
    if(braking==left){braking=left-1;if(left==1){v=0;te_stop_key();}}
   }
  }
  l[i]=r[i]=clampi(v,-32768,32767);
 }
}

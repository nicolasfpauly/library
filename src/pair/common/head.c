/* GPL-3.0-or-later with the OP-1 firmware permission. See LICENSE and NOTICE. */
/* Logical 320x160. cl_rect handles the physical panel and clipping. */
static const uint8_t rail[]={53,76,86,255},ghost[]={38,81,89,255};
// QATSI's 16 coverage levels, blended over the actual RGB565 underlay.
static int panel_pos(int x){return (x*cl_rows+160)/320;}
static void ink_at(int x,int y,const uint8_t*c,int a){
 if((unsigned)x>=(unsigned)cl_rows||(unsigned)y>=(unsigned)cl_cols||a<=0)return;
 uint16_t *d=cl_fb+(cl_rows-1-x)*256+y;
 int fg=cl_565(c),bg=*d;
 if(a>=15){*d=fg;return;}
 int b=16-a;
 *d=((((fg&0xf81f)*a+(bg&0xf81f)*b)>>4)&0xf81f)|
    ((((fg&0x7e0)*a+(bg&0x7e0)*b)>>4)&0x7e0);
}
static void stroke(void*r,int x,int y,int u,int v,const uint8_t*c){
 (void)r;
 x=panel_pos(x);u=panel_pos(u);y=panel_pos(y);v=panel_pos(v);
 int dx=u-x,dy=v-y,ax=lt_distance(dx),ay=lt_distance(dy);
 int flat=ax>=ay,n=flat?ax:ay;
 if(!n){ink_at(x,y,c,15);return;}
 int f=(flat?y:x)*256,inc=(flat?dy:dx)*256/n;
 for(int i=0;i<=n;i++,f+=inc){
  int a=flat?x+(dx<0?-i:i):y+(dy<0?-i:i);
  int b=f>>8,t=(f&255)>>4;
  for(int k=-1;k<=2;k++)ink_at(flat?a:b+k,flat?b+k:a,c,20-lt_distance(k*16-t));
 }
}
static void wheel(void*r,int x,int y,int rad,const uint8_t*c){
 (void)r;
 if(x < -rad-2||x>321+rad)return;
 int rr=panel_pos(rad);x=panel_pos(x);y=panel_pos(y);
 for(int i=-rr-1;i<=rr+1;i++)for(int j=-rr-1;j<=rr+1;j++){
  int d=i*i+j*j;
  int a=21-lt_distance(d-rr*rr)*8/rr;
  if(d<=4)a=clampi(28-6*d,0,15);
  ink_at(x+i,y+j,c,a);
 }
}
// Heights are in sixteenths of a native pixel. Only read resident audio.
// Outside the cache interpolate neighbouring peak centres for narrow bins.
static int wave_peak(int k){
 if(te_retiring||te_building||te.npk<1||!te.pk||!te.pk_lo)return 0;
 k=clampi(k,0,te.npk-1);
 return te.pk[k]>-te.pk_lo[k]?te.pk[k]:-te.pk_lo[k];
}
static int wave_y(int lo,int hi,int detail){
 if(hi<=lo||lo<0||hi>te.a1||te_retiring||te_building)return 0;
 int peak=0,sum=0,pos=lo;
 if(te.rb&&te.job==TE_J_NONE&&hi-lo<=320){
  while(pos<hi){
   int base=pos&~(TE_STEP-1);
   const int16_t *data=rb_find(base);
   if(!data)break;
   int end=hi<base+TE_STEP?hi:base+TE_STEP;
   for(;pos<end;pos++){
    int v=data[pos-base];sum+=v;
    if(lt_distance(v)>peak)peak=lt_distance(v);
   }
  }
 }
 if(pos!=hi){
  detail=0;
  if(te.npk>0&&hi-lo<TE_PK){
   int q=clampi((lo+hi)/2-TE_PK/2,0,te.a1-1),k=q/TE_PK,t=q%TE_PK;
   peak=(wave_peak(k)*(TE_PK-t)+wave_peak(k+1)*t)/TE_PK;
  }else for(int k=lo/TE_PK;k<te.npk&&k*TE_PK<hi;k++){
   int v=wave_peak(k);if(v>peak)peak=v;
  }
 }
 int centre=(lo+hi)/2;
 int gain=centre>=te.s0&&centre<te.s1?(lt_env(centre)*lt.level)>>15:32768;
 peak=(peak*gain)>>15;
 int height=clampi(peak*1680/(peak+15900),0,71*16);
 int y=122*16-height;
 if(detail){
  int signed_pcm=clampi(((sum/(hi-lo))*gain)>>15,-32768,32767);
  int sample=86*16-((signed_pcm*36)>>11);
  y+=(sample-y)*detail/256;
 }
 return (y*cl_rows+160)/320;
}
static void wave_detail(int first,int last,int mid,int span,int a,int b){
 int x0=panel_pos(first),x1=panel_pos(last),width=panel_pos(290);
 int detail=clampi(16*width-span,0,14*width)*256/(14*width);
 // A partial cache must not switch between two baselines mid-curve.
 if(detail){
  int lo=clampi(mid-span*3/5,0,te.a1-1),hi=clampi(mid+span*3/5,0,te.a1-1);
  for(int pos=lo&~(TE_STEP-1);pos<=hi;pos+=TE_STEP)
   if(!te.rb||!rb_find(pos)){detail=0;break;}
 }
 // Binomial smoothing, with less filtering at sample resolution.
 int radius=detail>192?1:detail>0?2:4;
 static int points[9]; // UI only, filled before the first output column.
 int prev=0,y=0;
 int pad=radius==4?1:0,older=0,recent=0;
 int start=panel_pos(a<0?0:a>320?320:a),stop=panel_pos(b<0?0:b>320?320:b);
 int delta=span/width,rem=span%width;
 int offset=x0-radius-pad-cl_rows/2;
 int phase=offset*rem;
 int lo=mid+offset*delta+phase/width;
 phase%=width;
 if(phase<0){phase+=width;lo--;}
 for(int x=x0-radius-pad;x<=x1+radius+pad+1;x++){
  int hi=lo+delta;
  phase+=rem;if(phase>=width){phase-=width;hi++;}
  int s=clampi(lo,0,te.a1-1),e=clampi(hi,s+1,te.a1);
  for(int j=0;j<2*radius;j++)points[j]=points[j+1];
  int v=wave_y(s,e,detail);lo=hi;
  // Spread a one-column transient before smoothing the envelope.
  if(pad){
   int tip=older<recent?older:recent;
   points[2*radius]=tip<v?tip:v;
   older=recent;recent=v;
  }else points[2*radius]=v;
  int u=x-radius-pad;
  if(u<x0)continue;
  int next;
  if(radius==1)next=(points[0]+6*points[1]+points[2]+4)/8;
  else if(radius==2)next=(points[0]+4*points[1]+6*points[2]+4*points[3]+points[4]+8)/16;
  else next=(points[0]+points[8]+8*(points[1]+points[7])+28*(points[2]+points[6])+56*(points[3]+points[5])+70*points[4]+128)/256;
  if(u==x0){prev=y=next;continue;}
  int l=(prev+y)/2,h=(next+y)/2;
  if(l>h){int t=l;l=h;h=t;}
  if(y<l)l=y;
  if(y>h)h=y;
  const uint8_t *colour=u-1>=start&&u-1<=stop?c_blue:ghost;
  int weight=17;
  for(int i=(l-weight)>>4;i<=(h+weight)>>4;i++){
   int d=i*16;
   ink_at(u-1,i,colour,weight-(d<l?l-d:d>h?d-h:0));
  }
  prev=y;y=next;
 }
}
// A strip of sixteen physical columns is sufficient for a rounded 4px step.
// Max coverage at joins avoids bright beads where straight lines meet arcs.
static uint8_t snake_ink[16][128];
static void snake_dot(int x,int y){
 for(int u=(x-21)>>4;u<=(x+21)>>4;u++){
  int dx=u*16-x;
  for(int v=(y-21)>>4;v<=(y+21)>>4;v++){
   int dy=v*16-y,i=v-32;
   if((unsigned)i>=128)continue;
   int a=(420-dx*dx-dy*dy)>>4;
   if(a>snake_ink[u&15][i])snake_ink[u&15][i]=a>15?15:a;
  }
 }
}
static void snake_line(int x,int y,int u,int v){
 int dx=u-x,dy=v-y;
 int n=(lt_distance(dx)+lt_distance(dy)+7)>>3;
 int sx=dx<0?-8:dx?8:0,sy=dy<0?-8:dy?8:0;
 for(int i=0;i<n;i++)snake_dot(x+i*sx,y+i*sy);
 snake_dot(u,v);
}
static void snake_flush(int x,int a,int b){
 uint8_t *col=snake_ink[x&15];
 for(int i=0;i<128;i++)if(col[i]){
  ink_at(x,i+32,x>=a&&x<=b?c_blue:ghost,col[i]);col[i]=0;
 }
}
static void wave_draw(int first,int last,int mid,int span,int a,int b){
 if(span<=290){wave_detail(first,last,mid,span,a,b);return;}
 int x0=panel_pos(first),x1=panel_pos(last),flush=x0-2;
 int start=panel_pos(clampi(a,0,320)),end=panel_pos(clampi(b,0,320));
 int old=0,from=x0*16;
 // Each bin uses all its samples.
 for(int x=first;x<=last;){
  int next=x+4<last?x+4:last;
  int lo=clampi(mid+(int)(((int64_t)(x-160)*span)/290),0,te.a1-1);
  int hi=clampi(mid+(int)(((int64_t)(next-160)*span)/290),lo+1,te.a1);
  int y=wave_y(lo,hi,0),at=panel_pos(x)*16;
  if(x!=first){
   int dir=y>old?1:-1,rad=clampi(lt_distance(y-old)/2,0,panel_pos(2)*16);
   if(rad>at-from)rad=at-from;
   if(rad>x1*16-at)rad=x1*16-at;
   while(flush<(from>>4)-2)snake_flush(flush++,start,end);
   snake_line(from,old,at-rad,old);
   while(flush<(at>>4)-5)snake_flush(flush++,start,end);
   for(int i=0;i<=8;i++){
    int j=8-i,p=rad*i*i/64,q=rad*j*j/64;
    snake_dot(at-q,old+dir*p);
    snake_dot(at+p,y-dir*q);
   }
   snake_line(at,old+dir*rad,at,y-dir*rad);
   from=at+rad;
  }
  old=y;
  if(next==last)break;
  x=next;
 }
 while(flush<(from>>4)-2)snake_flush(flush++,start,end);
 snake_line(from,old,x1*16,old);
 while(flush<=x1+6)snake_flush(flush++,start,end);
}
static int lt_x(int pos,int mid,int span){return 160+(int)(((int64_t)(pos-mid)*290)/span);}
#include "assets/transport.h"
static void lt_transport(void){
 const uint16_t *const *set=cl_rows==320?panels320:cl_rows==376?panels376:panels400;
 for(int i=0;i<3;i++){
  if((i==1&&!lt.loop)||(i==2&&!lt.metro))continue;
  const uint16_t *p=set[i==2?2+((lt.clock/lt.beat)&1):i];
  for(;p[1];p+=2){
   int x=p[0]>>6,y=p[0]&63;
   if(y<cl_cols)cl_fb[(cl_rows-1-x)*256+y]=p[1];
  }
 }
}
static void speed_label(int alpha){
 if(!alpha)return;
 const uint8_t (*glyph)[321]=cl_rows==320?speed320:cl_rows==376?speed376:speed400;
 int v=(lt.rate*100+32768)>>16,ids[]={lt.stretch?12:11,v/100,10,v/10%10,v%10};
 int x=panel_pos(268),y=panel_pos(49);
 for(int j=0;j<5;j++){
  const uint8_t *g=glyph[ids[j]];
  for(int k=0;k<320;k++)if(g[k+1])
   ink_at(x+(k&15)-1,y+(k>>4),c_white,(g[k+1]*alpha+127)/255);
  x+=g[0]+(j<3);
 }
}
// Soft 2px tape-grey outline. Evaluate only the outer strips and corners.
static void clip_bed(int left,int right){
 static const uint8_t tape[]={101,101,121,255};
 int l=panel_pos(left),r=panel_pos(right),top=panel_pos(42),bottom=panel_pos(130);
 int rad=panel_pos(7),edge=panel_pos(2);
 if(r-l<2*rad)rad=(r-l)/2;

 for(int x=clampi(l-edge,0,cl_rows-1);x<=r+edge&&x<cl_rows;x++){
  int dx=x-l<r-x?x-l:r-x;
  int pad=dx<rad?rad:0;

  int alpha=dx==0?11:lt_distance(dx)==1?5:0;
  if(alpha&&pad)for(int y=top+pad;y<=bottom-pad;y++)ink_at(x,y,tape,alpha);
  for(int d=-edge;d<(pad?pad:edge);d++){
   int coverage=d==0?11:lt_distance(d)==1?5:0;
   if(pad){
    int i=rad-dx,j=rad-d,dist=i*i+j*j-rad*rad;

    coverage=clampi(12-(lt_distance(dist)*7)/(2*rad),0,11);
   }
   ink_at(x,top+d,tape,coverage);ink_at(x,bottom-d,tape,coverage);
  }
 }
}
// Q4 centre, both axes antialiased. No rounding to a whole timeline pixel.
static void scrub_ring(int sample){
 int cx=panel_pos(15)*16+(int)((int64_t)sample*panel_pos(290)*16/te.a1);
 int cy=panel_pos(151)*16,r=panel_pos(4)*16;
 for(int i=(cx-r-24)>>4;i<=(cx+r+24)>>4;i++)for(int j=(cy-r-24)>>4;j<=(cy+r+24)>>4;j++){
    int x=i*16-cx,y=j*16-cy,d=x*x+y*y;
    int q=21-lt_distance(d-r*r)/(2*r);
    if(d<1024)q=clampi(28-d/42,0,15);
    ink_at(i,j,c_blue,q);
 }
}
static void lt_draw(void*r){
 if(!lt.rate||!lt.beat||!te.a1)return;
 int mid=lt.focus==1?te.s0:lt.focus==2?te.s1:te.head;
 int span=lt_span();
 // Pin the view at the clip edges so the full width remains useful.
 mid=span>=te.a1?te.a1/2:clampi(mid,span/2,te.a1-span/2);
 int cursor=lt_x(te.head,mid,span);
 int left=lt_x(0,mid,span),right=lt_x(te.a1,mid,span);
 int a=lt_x(te.s0,mid,span),b=lt_x(te.s1,mid,span);
 int flash=lt.flash&&(uint32_t)((CYCLES()|1)-lt.flash)<100000000u;
 if(!flash)lt.flash=0;
 uint32_t h=0x18c00000u;

 int values[]={lt.grid,lt.speed_alpha,te.rb_at[0],te.rb_at[1],te.rb_at[2],te.rb_at[3],span,te.job,lt.blue,mid,te.head,te.s0,te.s1,lt.fi,lt.fo,lt.level,lt.rate,lt.stretch,lt.metro,lt.loop,lt.reverse,lt.beat,lt.clock/2048,flash,shift_held,te.pk_done,lt.focus};
 for(unsigned i=0;i<sizeof values/sizeof *values;i++)h=h*33+values[i];
 op1_screen_hash(0,h);
 cl_rect(r,0,0,320,160,cl_black);
 lt_transport();
 char text[20],*q;
 if(te.gain_db2){
  int v=lt_distance(te.gain_db2);text[0]=te.gain_db2>0?'+':'-';
  q=put_u(text+1,v/2,1);*q++='.';put_u(q,(v%2)*5,1);lib_cat(q,"dB");
  cl_native(r,27,227,1,11,1,text,c_red,cl_black,70);
 }
 if(lt.reverse){stroke(r,25,2,20,6,c_white);stroke(r,20,6,25,10,c_white);}
 clip_bed(left,right);
 wave_draw(clampi(left,0,319),clampi(right,0,319),mid,span,a,b);
 for(int i=0;i<2;i++){
  int x=i?b:a,side=i?-1:1;
  const uint8_t*c=i?c_red:c_blue;
  if(x>=0&&x<320){stroke(r,x,49,x,122,c);stroke(r,x,49,x+side*7,49,c);}
  if(shift_held){
   int f=lt_x(i?te.s1-lt.fo:te.s0+lt.fi,mid,span);
   c=i?c_white:c_green;
   if(f!=x&&(f>=0||x>=0)&&(f<320||x<320)){
    int lo=clampi(x<f?x:f,0,319),hi=clampi(x>f?x:f,0,319);
    int prev=0;
    for(int u=lo;u<=hi;u++){
     int t=(int)(((int64_t)(u-x)*256)/(f-x));
     int y=122-((73*t*t*(768-2*t))>>24);
     if(u>lo)stroke(r,u-1,prev,u,y,c);
     prev=y;
    }
   }
   if(f>=0&&f<320&&f!=x){
    for(int y=58;y<122;y+=5)cl_rect(r,f,y,1,2,ghost);
    wheel(r,f,49,5,c);
   }
  }
 }
 speed_label(lt.speed_alpha);
 stroke(r,160,33,160,41,c_blue);
 if(cursor>=0&&cursor<320)stroke(r,cursor,42,cursor,134,c_blue);
 
 if(flash)wheel(r,lt_x(lt.snap,mid,span),49,8,c_white);
 if(shift_held)for(int i=0;i<te.non;i++){
  if(te.on[i]<mid-span||te.on[i]>mid+span)continue;
  cl_rect(r,lt_x(te.on[i],mid,span),127,2,2,c_grey);
 }
 // Project each beat independently to prevent cumulative pixel drift.
 int step=lt_grid_step(),bar=lt.grid==3?1:4<<lt.grid;
 int firstBeat=(mid-te.s0-span)/step-1;
 for(int j=firstBeat;;j++){
  int x=lt_x(te.s0+j*step,mid,span);
  if(x>=320)break;
  if(x>=0)cl_rect(r,x,j%bar?138:134,j%bar?1:2,j%bar?6:10,x>=a&&x<=b?c_white:c_grey);
 }
 int err=lt_length()%lt.beat;
 if(err<=1||err>=lt.beat-1)wheel(r,b,138,3,c_green);
 cl_rect(r,15,150,290,2,rail);
 int start=(int)((int64_t)te.s0*290/te.a1),stop=(int)((int64_t)te.s1*290/te.a1);
 cl_rect(r,15+start,150,stop-start,2,c_green);
 scrub_ring(te.head);
 if(te.job==TE_J_SCAN){
  cl_rect(r,15,156,290,2,rail);
  cl_rect(r,15,156,(int)((int64_t)te.pk_done*290/te.a1),2,c_white);
 }else if(lt.zoom||lt.blue){
  int l=(int)((int64_t)clampi(mid-span/2,0,te.a1)*290/te.a1);
  int h=(int)((int64_t)clampi(mid+span/2,0,te.a1)*290/te.a1);
  cl_rect(r,15+l,157,h>l?h-l:1,1,c_white);
 }
 if(lt.focus)cl_rect(r,15+(int)((int64_t)(lt.focus==1?te.s0:te.s1)*290/te.a1),147,2,9,c_white);
}

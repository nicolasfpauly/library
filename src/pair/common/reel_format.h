#ifndef REEL_SNP_FORMAT
#define REEL_SNP_FORMAT
#define SNAP_DIR "/yaffs2/user/tapes"
#define SNAP_KEEP (64u<<20)
#define SNAP_MAGIC 0x31504e53u
#define SNAP_DONE 0x454e4f44u
typedef struct {
    uint32_t magic,bytes,rate,frames,end,bpm10;
    int32_t loop,lo,hi,marks,mark[32],count[4];
    op1_tape_clip clip[512];
} snap_header;
typedef struct { uint32_t crc,done; } snap_tail;
static uint32_t snap_sum(uint32_t v,const void *buf,int n){
    static const uint32_t lut[16]={0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,
      0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c};
    const uint8_t*p=buf;
    while(n--){v^=*p++;v=(v>>4)^lut[v&15];v=(v>>4)^lut[v&15];}return v;
}
#endif

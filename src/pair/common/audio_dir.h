#pragma once
/* R246 read-only directory ABI, shared with the browser. */
#define BOPEN(p) (((void*(*)(const char*))0x01A9B450)(p))
#define BCLOSE(d) (((int(*)(void*))0x01A9B74C)(d))
static const char *BNEXT(void*d,int*t,int*z){
    const uint8_t *e=((const uint8_t*(*)(void*))0x01A9B648)(d);
    if(!e)return 0;
    const uint8_t *o=*(const uint8_t*const*)(e+0x10c);
    *t=o?*(const int32_t*)(o+0x64):0;
    *z=*t==1?*(const int32_t*)(o+0x68):0;
    return (const char*)e+11;
}

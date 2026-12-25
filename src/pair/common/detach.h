/* HK 3.4 beta 25. Only the main loop reads the detached exchange image.
   DISK start precedes USB ownership, so never treat start alone as a detach. */
static struct {int active,queued,tries;uint32_t since;} detach;
static void detach_reset(void){
 detach.active=detach.queued=detach.tries=0;
}
static void detach_queue(uint32_t now){
 detach.active=0;detach.queued=1;detach.tries=0;detach.since=now;
}
static int detach_step(int usb,int busy,uint32_t now){
 if(usb){detach.active=1;detach.queued=0;return 0;}
 if(detach.active)detach_queue(now);
 if(!detach.queued||busy)return 0;
 if((uint32_t)(now-detach.since)<(detach.tries?100000000u:40000000u))return 0;
 detach.since=now;
 inbox_ready=clips_ready=0;
 inbox_read(&kn_img_dev);
 clips_read(&kn_img_dev);
 // Never repeat a partially completed batch or overwrite an existing name.
 if(!inbox_ready&&!record_ready&&!clips_ready&&!added&&!existing&&!refused){
#ifdef REEL_SNP_FORMAT
   kn_fat_dir_t tapes;
   if(!kn_fat_mount(&iv,&kn_img_dev)&&!kn_fat_opendir(&iv,RX_DIR,&tapes)){detach.queued=0;return 1;}
#endif
   if(++detach.tries<9)return 0;
   detach.queued=0;
   return -1;
 }
 detach.queued=0;
 return 1;
}

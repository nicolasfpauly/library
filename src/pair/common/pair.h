/* NFP audio pair v1. Main loop opens files synchronously; never retain the supplied path.
   Only the shared output callback runs on the audio thread. Tables are frozen by HK. */
#include "../../op1_link.h"
typedef struct {
 uint32_t size,version;
 int (*busy)(void);
 int (*open_file)(const char *path,int samples);
 void (*mix)(int16_t*,int16_t*);
} EditorAPI;
typedef struct {
 uint32_t size,version;
 int (*busy)(void);
 int (*ensure_audio)(void);
 void (*back)(void);
 void (*browse)(void);
} LibraryAPI;
static const EditorAPI *editor;
static const LibraryAPI *library;
static int published;
static void bind_pair(void){
 if(!published)return;
 const EditorAPI *e=op1_link_get("clipeditor.ui",1,sizeof(EditorAPI));
 const LibraryAPI *l=op1_link_get("library.ui",1,sizeof(LibraryAPI));
 if(e&&l&&e->version==1&&l->version==1&&e->busy&&e->open_file&&e->mix&&l->busy&&l->ensure_audio&&l->back&&l->browse){
  editor=e;library=l;
 }
}

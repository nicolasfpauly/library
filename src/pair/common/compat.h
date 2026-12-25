// Additional 3.4 imports used by the original tapeedit 1.7.0.
// Enable only when building against 3.3.2 headers. Runtime requires beta 22.
int op1_tape_tool_edit(int,int32_t,int32_t,int);
void op1_tape_notes_stale(int);
void *op1_heap_alloc(unsigned);
void op1_heap_free(void*);
int op1_sampler_preset_room(void);
int op1_sampler_preset_add(const char*,int32_t);
void op1_save_clock_word(const char*);
int op1_out_post_set2(void (*fn)(int16_t*,int16_t*));

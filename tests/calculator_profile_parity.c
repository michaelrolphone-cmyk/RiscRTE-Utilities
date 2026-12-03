/* Host provider boundary only: the Calculator controller, state, native layout,
 * paper hit-testing and edge filtering below are production sources unchanged. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PORTABLE_NOVA_UI
#define PORTABLE_CALCULATOR_NATIVE_UI
#define PORTABLE_PAPER_UTILITIES
#include "../Apps/calculator.c"

unsigned fixture_draws,fixture_frames;
static int width,height,paper;
static unsigned refreshes,position,event_count;
static calculator oracle;
static char pending_key;
typedef struct {t5_app_input_t input;t5_app_contact_t contact;char key;} event;
static event events[4096];
static event current;
static t5_app_api_v1 api;
static int32_t get_width(void){return width;}
static int32_t get_height(void){return height;}
static void clear(void){fixture_draws++;}
static void fill(int32_t x,int32_t y,int32_t w,int32_t h,bool black){
 (void)black;assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=width&&y+h<=height);fixture_draws++;
}
static void present(bool full){(void)full;fixture_frames++;}
static bool contact(t5_app_contact_t*out){*out=current.contact;return true;}
static void paper_begin(void){fixture_draws++;}
static void paper_text(int x,int y,int w,const char*s,unsigned f,bool heading,bool black){
 (void)x;(void)y;(void)w;(void)s;(void)f;(void)heading;(void)black;fixture_draws++;
}
static int paper_measure(const char*s,bool heading){(void)heading;return (int)strlen(s)*4;}
static void paper_contact(springboard_contact*out){
 *out=(springboard_contact){.valid=true,.tap_eligible=true,.down=current.contact.down,
 .began=current.contact.down,.released=current.input.tapped,
 .x=current.input.touch_x,.y=current.input.touch_y};
}
static const paper_presentation presentation={paper_begin,paper_text,paper_measure,paper_contact};
const paper_presentation*paper_presentation_get(void){return paper?&presentation:NULL;}
const t5_app_api_v1*t5_app_get_api(uint32_t version){assert(version==1);return &api;}
static void same(const calculator*a,const calculator*b){
 assert(a->value==b->value&&a->accumulator==b->accumulator&&a->repeat_value==b->repeat_value);
 assert(!strcmp(a->text,b->text)&&a->pending==b->pending&&a->repeat==b->repeat);
 assert(a->editing==b->editing&&a->waiting==b->waiting&&a->error==b->error);
}
static void refresh(void){
 calculator before=calculator_state;
 unsigned selected=calculator_selected,frames=fixture_frames,draws=fixture_draws;
 int old_width=width,old_height=height;
 /* Actual geometry rebuild plus render while preserving the same stored model. */
 width=old_height;height=old_width==old_height?old_width+80:old_width;
 if(!paper)assert(calculator_native_open(width,height));
 calculator_render();
 same(&before,&calculator_state);assert(selected==calculator_selected);
 assert(fixture_frames>frames&&fixture_draws>draws);
 width=old_width;height=old_height;
 if(!paper)assert(calculator_native_open(width,height));
 calculator_render();same(&before,&calculator_state);refreshes++;
}
static bool poll(t5_app_input_t*out,uint32_t wait){
 assert(wait==30);
 if(pending_key){calc_key(&oracle,pending_key);same(&oracle,&calculator_state);pending_key=0;refresh();}
 if(position==event_count)return false;
 current=events[position++];*out=current.input;pending_key=current.key;return true;
}
static void add(event e){assert(event_count<4096);events[event_count++]=e;}
static void button(uint32_t bits,char key){
 add((event){.input={.buttons=bits},.key=key});
 add((event){0}); /* Neutral edge rearms actual paper input helper. */
}
static void touch(unsigned index,char key){
 int x,y;
 if(paper){x=(80+(int)(index%4)*106)*width/480;y=(281+(int)(index/4)*106)*height/800;}
 else{calculator_native_rect r=calculator_native_geometry.keys[index];x=r.x+r.w/2;y=r.y+r.h/2;}
 assert(calculator_hit(x,y)==(int)index);
 add((event){.contact={true,x,y},.input={.touch_x=x,.touch_y=y}});
 add((event){.input={.tapped=true,.touch_x=x,.touch_y=y},.key=key});
 add((event){0});
}
int main(int argc,char**argv){
 assert(argc==7);width=atoi(argv[1]);height=atoi(argv[2]);paper=atoi(argv[3]);
 bool buttons=atoi(argv[4])!=0;const char*sequence=argv[5],*expected=argv[6];
 api=(t5_app_api_v1){.abi_version=1,.struct_size=sizeof(api),.screen_width=get_width,
 .screen_height=get_height,.clear=clear,.fill_rect=fill,.present=present,.poll=poll,.touch_contact=contact};
 calculator_api=&api;up_open(&api);calculator_native_active=!paper;calculator_menu=false;
 if(!paper)assert(calculator_native_open(width,height));
 calc_reset(&oracle);add((event){0});
 unsigned selected=0;
 for(const char*s=sequence;*s;s++){
  const char*keys="789/456*123-0.=+";const char*found=strchr(keys,*s);assert(found);unsigned index=(unsigned)(found-keys);
  if(buttons){while(selected!=index){button(T5_APP_BUTTON_RIGHT,0);selected=(selected+1)%16;}button(T5_APP_BUTTON_CONFIRM,*s);}
  else touch(index,*s);
 }
 app_main();assert(position==event_count&&refreshes==strlen(sequence));
 same(&oracle,&calculator_state);assert(calculator_state.error==CALC_OK);
 if(strcmp(calculator_state.text,expected)){fprintf(stderr,"%s -> %s expected %s\n",sequence,calculator_state.text,expected);return 1;}
 printf("{\"text\":\"%s\",\"value\":%lld,\"accumulator\":%lld,\"repeat_value\":%lld,\"pending\":%d,\"repeat\":%d,\"editing\":%d,\"waiting\":%d,\"error\":%d,\"refreshes\":%u,\"frames\":%u,\"draws\":%u}\n",
 calculator_state.text,(long long)calculator_state.value,(long long)calculator_state.accumulator,
 (long long)calculator_state.repeat_value,calculator_state.pending,calculator_state.repeat,
 calculator_state.editing,calculator_state.waiting,calculator_state.error,refreshes,fixture_frames,fixture_draws);
 return 0;
}

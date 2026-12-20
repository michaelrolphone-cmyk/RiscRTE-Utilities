/* Adapter-boundary fixture: runs prior real-provider/session suite too. */
#define main baseline_main
#define info physical_info
#include "rf_capability_canvas_test.c"
#undef info
#undef main
#include "PortableTouch.h"
#include "display-profile.h"
#define PORTABLE_RF_SHARED_CANVAS
#define PORTABLE_QUICK_ACTIONS
#define PORTABLE_ALARM_CLIENT
static bool native_custody_retained;
static void portable_adapter_retain_silent(void){native_custody_retained=true;}
static const risc_runtime_api_v1 *rt;
static const risc_display_output_api_v1 *display;
static risc_display_info_v1 info;
static risc_display_surface_v1 surface;
static uint32_t surface_format;
static bool paper_rotated,alarm_pixels_valid,previous_valid,paper_previous_valid;
static bool quick_modal,quick_replay_pending,quick_replay_delivery,quick_launch_pending,alarm_modal;
static uint64_t paper_token;
static uint16_t *alarm_pixels,*previous_pixels;
static void *paper_previous,*quick_background;
#include "rf_capability_canvas_adapter.inc"
static bool badge_info(void *ctx,risc_display_info_v1 *out) {
 if(!physical_info(ctx,out))return false;
 out->safe_insets.left=RISC_CO5300_SAFE_LEFT;out->safe_insets.top=RISC_CO5300_SAFE_TOP;
 out->safe_insets.right=RISC_CO5300_SAFE_RIGHT;out->safe_insets.bottom=RISC_CO5300_SAFE_BOTTOM;
 return true;
}
static void badge_aperture_contract(void) {
 width=RISC_CO5300_WIDTH;height=RISC_CO5300_HEIGHT;stride=width*2;
 pixels=calloc(height,stride);assert(pixels);
 risc_display_output_api_v1 d={.api_version=1,.struct_size=sizeof(d),.get_info=badge_info,
 .acquire=acquire,.release=release,.submit=submit,.present_status=status};
 canvas_provider provider;canvas_provider_init(&provider,&d,NULL,0);
 owned_canvas_api=&provider.api;input_provider_owned=&provider;
 assert(rf_adapter_canvas_open());
 unsigned left=RISC_CO5300_SAFE_LEFT,top=RISC_CO5300_SAFE_TOP;
 unsigned right=width-RISC_CO5300_SAFE_RIGHT,bottom=height-RISC_CO5300_SAFE_BOTTOM;
 assert(info.width==right-left&&info.height==bottom-top);
 uint32_t rev=portable_sdr_canvas_geometry_revision();
 assert(rev&&rf_adapter_canvas_geometry());
 const canvas_mapping *mapping=&provider.frames.mapping;
 unsigned x,y;int32_t tx,ty;
 assert(canvas_mapping_sample(mapping,left,top,&x,&y)&&x==0&&y==0);
 assert(canvas_mapping_sample(mapping,right-1,bottom-1,&x,&y)&&x==info.width-1u&&y==info.height-1u);
 assert(!canvas_mapping_sample(mapping,left-1,top,&x,&y)&&!canvas_mapping_sample(mapping,right,top,&x,&y));
 assert(canvas_mapping_admit(mapping,left,top,width,height));
 assert(canvas_mapping_contact(mapping,right-1,bottom-1,width,height,&tx,&ty)&&tx==(int32_t)info.width-1&&ty==(int32_t)info.height-1);
 assert(!canvas_mapping_admit(mapping,left-1,top,width,height)&&!canvas_mapping_admit(mapping,right,top,width,height));
 assert(!canvas_mapping_admit(mapping,left,top-1,width,height)&&!canvas_mapping_admit(mapping,left,bottom,width,height));
 /* RF opens a basic Canvas session without app-owned orientation. Model a
  * provider-driven mapping change, not an unsupported client orientation call. */
 provider.rotation=2;
 assert(!rf_adapter_canvas_geometry()&&portable_sdr_canvas_geometry_revision()==rev);
 paper_token=1;
 assert(portable_sdr_canvas_refresh_geometry()&&portable_sdr_canvas_geometry_revision()==rev);
 paper_token=0;
 assert(portable_sdr_canvas_refresh_geometry()&&portable_sdr_canvas_geometry_revision()>rev);
 assert(rf_adapter_canvas_geometry()&&info.width==right-left&&info.height==bottom-top);
 assert(canvas_mapping_contact(mapping,right-1,bottom-1,width,height,&tx,&ty)&&tx==0&&ty==0);
 assert(rf_canvas_close(&rf_canvas)==RF_CANVAS_READY);
 free(pixels);
 puts("RF provisioned CO5300 aperture, touch bounds and same-size geometry revision PASS");
}
int main(void) {
 assert(baseline_main()==0);
 width=240;height=240;format=RISC_DISPLAY_FORMAT_RGB565;stride=480;
 pixels=calloc(1,640*640*2);assert(pixels);physical_state=0;polls=0;
 risc_display_output_api_v1 d={.api_version=1,.struct_size=sizeof(d),.get_info=physical_info,
 .acquire=acquire,.release=release,.submit=submit,.present_status=status};
 canvas_provider provider;canvas_provider_init(&provider,&d,NULL,0);
 owned_canvas_api=&provider.api;input_provider_owned=&provider;
 with_input=true;deny_release=false;change_owner=false;rt=&owner;
 assert(rf_adapter_canvas_open());
 portable_touch t={0};assert(rf_adapter_touch_open(&t,rt));
 assert(rf_adapter_navigation_open()->reset(NULL));
 risc_input_navigation_frame_v1 navigation;
 assert(rf_adapter_navigation_poll(NULL,&navigation));
 assert(rf_adapter_navigation_foreground(NULL,NULL,0));
 assert(rf_adapter_touch_close(&t,rt));
 assert(portable_sdr_canvas_refresh_geometry()&&info.width==240);
 alarm_pixels=malloc(240*240*2);quick_background=malloc(240*240*2);
 previous_pixels=malloc(240*240*2);paper_previous=malloc(240*240/8);
 assert(alarm_pixels&&quick_background&&previous_pixels&&paper_previous);
 void *saved_alarm=alarm_pixels,*saved_quick=quick_background;
 width=320;stride=640;
 paper_token=42;
 assert(portable_sdr_canvas_refresh_geometry()&&info.width==240);
 assert(alarm_pixels==saved_alarm&&quick_background==saved_quick);
 paper_token=0;quick_modal=true;
 assert(portable_sdr_canvas_refresh_geometry()&&info.width==240);
 assert(alarm_pixels==saved_alarm&&quick_background==saved_quick);
 quick_modal=false;alarm_modal=true;
 assert(portable_sdr_canvas_refresh_geometry()&&info.width==240);
 assert(alarm_pixels==saved_alarm&&quick_background==saved_quick);
 alarm_modal=false;
 assert(!rf_adapter_canvas_geometry()&&info.width==240);
 assert(portable_sdr_canvas_refresh_geometry()&&info.width==320);
 assert(!quick_background&&!previous_pixels&&!paper_previous&&!alarm_pixels_valid);
 assert(rf_adapter_canvas_geometry());
 assert(rf_canvas_close(&rf_canvas)==RF_CANVAS_READY);
 free(alarm_pixels);alarm_pixels=NULL;free(pixels);
 badge_aperture_contract();
 puts("RF pre-draw geometry and modal buffer custody PASS");
 return 0;
}

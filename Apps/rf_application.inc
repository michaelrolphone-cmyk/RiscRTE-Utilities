#ifdef PORTABLE_RF_NATIVE_CANVAS
#include <inttypes.h>
#endif
#include "T5AppApi.h"
#include "utility_frame.h"
#include "RiscRuntimeV1.h"
#include "RiscKeyValueV1.h"
#include "rf_dsp.h"
#include "rf_presentation.h"
#include "rf_store.h"
#include "rf_signature_store.h"
#include "rf_temporal_files.h"
#include "rf_neural_store.h"
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
#include "PortableTextInputClient.h"
#ifdef PORTABLE_TEXT_INPUT_POLICY
#include "PortableTextInputPolicy.h"
#endif
#else
#include "PortableWatchKeyboard.h"
#endif
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#ifdef PORTABLE_NOVA_UI
#include "PortableNovaUi.h"
#else
#include "daily_draw.h"
#define NOVA_CYAN 0x19e3ffu
#define NOVA_DIM 0x0e4f5cu
#define NOVA_LINE 0x12262bu
#define NOVA_CAP 0x6b8288u
#define NOVA_TEXT 0xcfe9eeu
#define NOVA_WHITE 0xffffffu
#endif
#ifdef PORTABLE_ALARM_CLIENT
#include "PortableAppSleep.h"
#endif

#define PLOT_X 6
#define PLOT_Y 46
#ifdef PORTABLE_RF_NATIVE_CANVAS
/* Plot coordinates are native pixels on the opt-in color canvas; paper keeps
 * its established presentation. History remains 228 real bursts, independent
 * of display width. Extra pixels are evaluated by the renderer, not by scaling
 * a 240px framebuffer. The bounded history resolution is unchanged. */
#define RF_HISTORY_COLUMNS 228u
#define RF_NATIVE_STATUS_HEIGHT 36
#define RF_PLOT_MAX_H 438
#ifdef PORTABLE_RF_NATIVE_CANVAS
#define RF_PLOT_MAX_W 1024
#define RF_PLOT_MAX_SIDE 1024
#else
#define RF_PLOT_MAX_W 228
#define RF_PLOT_MAX_SIDE 438
#endif
#define PLOT_W rf_plot_width
#define PLOT_H rf_plot_height
#define HISTORY_H (PLOT_H<RF_PLOT_MAX_H?PLOT_H:RF_PLOT_MAX_H)
static int ui_height=240,rf_plot_width=228,rf_plot_height=166;
static bool rf_native_canvas;
#else
#define PLOT_W 228
#define PLOT_H (ui_height-74)
#define RF_PLOT_MAX_H 438
static int ui_height=240;
#endif
static const paper_presentation *paper;
static springboard_contact paper_contact;
#define FRAME_MS 100u
#define PREFERRED_RATE 80000000u
#ifndef RF_RETURN_APP
#ifdef PORTABLE_RETURN_APP
#define RF_RETURN_APP PORTABLE_RETURN_APP
#endif
#endif
#ifndef RF_STORAGE_INSTANCE
#define RF_STORAGE_INSTANCE 0u
#endif
#ifndef RF_APP_DATA_INSTANCE
#define RF_APP_DATA_INSTANCE 3u
#endif
static const t5_app_api_v1 *app;
static const risc_runtime_api_v1 *runtime;
static const risc_key_value_v1 *storage;
static risc_runtime_capability_v1 store_grant;
static risc_radio_iq_capabilities_v1 receiver_caps;
static bool receiver_extended;
static unsigned receiver_scroll;
static uint32_t burst_at,last_burst_at;
static bool burst_gap;
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
/* Only the continuous foreground profile retries clean, transient failures.
 * Three further attempts, separated by 250/500/1000 ms, then explicit Start.
 * Provider custody is never inferred from an error: CLEANUP_RETAINED follows
 * the existing suspend-only drain before any ordinary app work can resume. */
#define RF_CAPTURE_RETRY_LIMIT 3u
#define RF_CAPTURE_RETRY_BASE_MS 250u
static unsigned capture_retries;
static uint32_t capture_retry_at,capture_retry_delay,capture_ok_count,capture_fault_count;
static void capture_retry_reset(void){capture_retries=0;capture_retry_at=capture_retry_delay=0;}
static bool capture_retryable(int result){
 return result==RISC_RADIO_IQ_PLL_FAILED||result==RISC_RADIO_IQ_PBUS_FAILED||
        result==RISC_RADIO_IQ_DUMP_TIMEOUT||result==RISC_RADIO_IQ_BUSY;
}
static void capture_recovery_log(const char *state,int result){
 char line[128];snprintf(line,sizeof(line),"SDR %s rc=%d retry=%u/%u wait_ms=%lu ok=%lu faults=%lu",
  state,result,capture_retries,RF_CAPTURE_RETRY_LIMIT,(unsigned long)capture_retry_delay,
  (unsigned long)capture_ok_count,(unsigned long)capture_fault_count);waterfall_log(line);
}
#endif

typedef struct {
 rf_dsp_state spectrum;
#ifdef PORTABLE_RF_NATIVE_CANVAS
 uint8_t history[RF_HISTORY_COLUMNS][RF_PLOT_MAX_H];
#else
 uint8_t history[PLOT_W][RF_PLOT_MAX_H];
#endif
 uint32_t pairs[RF_DSP_MAX_FFT],filtered_amplitude[RF_DSP_MAX_FFT];
 rt_library event_library;
 rt_files event_files;
 rt_segmenter event_segment,event_training;
 rt_matcher event_match;
 rn_trainer event_neural;
} rf_bulk_state;
static rf_bulk_state *rf_bulk;
/* The selected Runtime loads module BSS in PSRAM. Legacy adapters without
 * optional bulk allocation use this bounded resident block, never heap malloc. */
static rf_bulk_state rf_resident_bulk;
static bool rf_bulk_allocated;
#define spectrum (rf_bulk->spectrum)
#define history (rf_bulk->history)
#define burst_pairs (rf_bulk->pairs)
#define filtered_amplitude (rf_bulk->filtered_amplitude)
#define event_library (rf_bulk->event_library)
#define event_files (rf_bulk->event_files)
#define event_segment (rf_bulk->event_segment)
#define event_training (rf_bulk->event_training)
#define event_match (rf_bulk->event_match)
#define event_neural (rf_bulk->event_neural)

static rf_background ambient;
static uint32_t foreground_power[128];
static rf_preferences prefs;
static rf_label labels[RF_LABEL_MAX],editing,deleted;
static rf_dsp_config dsp_config;
static bool urgent_draw;
static bool owned,uncertain,running,frozen,dirty,store_acquired,capture_error,input_waiting,input_gap,capture_requested;
static uint32_t last_pcm_at;
static bool lab_edit,cursor_visible,contact_down,contact_plot,contact_drag,contact_moved,started;
static bool label_active[RF_LABEL_MAX],level_valid[RF_LABEL_MAX];
static int16_t label_db[RF_LABEL_MAX],label_snr[RF_LABEL_MAX];
#ifdef PORTABLE_RF_NATIVE_CANVAS
static uint16_t spec_levels[RF_PLOT_MAX_W],fall_levels[RF_PLOT_MAX_SIDE],peak_levels[RF_PLOT_MAX_W];
static int16_t spec_db[RF_PLOT_MAX_W],fall_db[RF_PLOT_MAX_SIDE];
#else
static uint16_t spec_levels[PLOT_W],fall_levels[RF_PLOT_MAX_H],peak_levels[PLOT_W];
static int16_t spec_db[PLOT_W],fall_db[RF_PLOT_MAX_H];
#endif
static uint16_t history_next,history_count,pending_save,load_errors;
static bool storage_discard_confirm;
#ifdef PORTABLE_RF_NATIVE_CANVAS
static uint32_t history_times[RF_HISTORY_COLUMNS];
#else
static uint32_t history_times[PLOT_W];
#endif
static uint32_t rendered,recorded_transform,sample_rate,painted;
static int controls_scroll,controls_touch_y,controls_touch_scroll;
static bool contact_controls;
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
static unsigned view,page,list_scroll;
static portable_text_client text_client;
#ifdef PORTABLE_TEXT_INPUT_POLICY
static portable_text_checkpoint_client text_checkpoint;
static bool text_policy_continuity;
#endif
static risc_text_entry_state_v1 text_state;
static bool text_active,text_closing,text_home,home_exit_requested,home_refusal_pending;
bool portable_app_before_home(void);
static unsigned text_return_page;
#else
static unsigned view,page,list_scroll,key_page,key_choice;
#endif
static int edit_slot,undo_slot,drag_origin,pill_x,pill_y,pill_w,pill_h;
static uint32_t cursor_hz;
static const char *message,*store_message,*toast_message;
static uint32_t toast_until;
static uint32_t palette[256];
static const uint32_t label_colors[8]={0xffd24au,0xff7a1au,0xff3d71u,0xb24dffu,0x6d7bffu,0x3d9bffu,0x3dff9au,0x9be15du};
static const char *palette_names[5]={"NOVA","INFERNO","VIRIDIS","GRAY","JET"};
static const char *window_names[5]={"RECT","HANN","HAMMING","BLACKMAN","FLAT TOP"};
enum {PAGE_MAIN,PAGE_CONTROLS,PAGE_LABEL,PAGE_KEYBOARD,PAGE_SIGNATURES,PAGE_SIGNATURE_EDIT,PAGE_EVENTS,PAGE_EVENT_LABEL,PAGE_EVENT_CAPTURE,PAGE_EVENT_EXAMPLES,PAGE_RECEIVER,PAGE_SHARED,PAGE_SHARED_EDIT,PAGE_SHARED_CAPTURE};
static int clamp_int(int n,int low,int high){return n<low?low:n>high?high:n;}
static int abs_int(int n){return n<0?-n:n;}
static bool hit(int x,int y,int l,int t,int w,int h){return x>=l && y>=t && x<l+w && y<t+h;}
static uint32_t fade(uint32_t c,unsigned a){return (((((c>>16)&255)*a/255)<<16)|((((c>>8)&255)*a/255)<<8)|((c&255)*a/255));}
#ifdef PORTABLE_RF_NATIVE_CANVAS
static bool native_plot_page(void){return rf_native_canvas&&page==PAGE_MAIN&&started&&view<2;}
static int plot_screen_width(void){return rf_native_canvas?app->screen_width():240;}
static int plot_screen_height(void){return rf_native_canvas?app->screen_height():ui_height;}
static int header_x(int x){return native_plot_page()?(x>=188?plot_screen_width()-240+x:x*(plot_screen_width()-55)/185):x;}
static int footer_y(void){return native_plot_page()?plot_screen_height():ui_height;}
#endif
static bool ui_stretched(void){return page==PAGE_MAIN?(view==2||!started):page!=PAGE_CONTROLS;}
static int ui_scale(void){return paper?app->screen_width()/240:1;}
#ifdef PORTABLE_RF_NATIVE_CANVAS
/* Legacy page models retain their logical control coordinates, but each
 * primitive is laid out directly on the native surface. No glyph bitmap or
 * finished page is enlarged. Controls use extra height as scrollable space. */
static int native_page_height(void){return page==PAGE_CONTROLS?ui_height:240;}
static int native_edge(int value,int physical,int logical){return value>=0?(value*physical+logical-1)/logical:value*physical/logical;}
static int ui_x(int x){if(rf_native_canvas)return native_plot_page()?x:native_edge(x,app->screen_width(),240);return x*ui_scale()+(paper?0:(app->screen_width()-240)/2);}
static int ui_y(int y){if(rf_native_canvas)return native_plot_page()?y:native_edge(y,app->screen_height(),native_page_height());return paper?(ui_stretched()?y*app->screen_height()/240:y*ui_scale()):y+(app->screen_height()-240)/2;}
static int ui_unx(int x){if(rf_native_canvas)return x<0||x>=app->screen_width()?-1:native_plot_page()?x:x*240/app->screen_width();return paper?x/ui_scale():utility_color_x(app,x);}
static int ui_uny(int y){if(rf_native_canvas)return y<0||y>=app->screen_height()?-1:native_plot_page()?y:y*native_page_height()/app->screen_height();return paper?(ui_stretched()?y*240/app->screen_height():y/ui_scale()):utility_color_y(app,y);}
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
static unsigned native_face(unsigned face){return face;}
#endif
#else
static int ui_x(int x){return x*ui_scale()+(paper?0:(app->screen_width()-240)/2);}
static int ui_y(int y){return paper?(ui_stretched()?y*app->screen_height()/240:y*ui_scale()):y+(app->screen_height()-240)/2;}
static int ui_unx(int x){return paper?x/ui_scale():utility_color_x(app,x);}
static int ui_uny(int y){return paper?(ui_stretched()?y*240/app->screen_height():y/ui_scale()):utility_color_y(app,y);}
#endif
static void fill(int x,int y,int w,int h,uint32_t c){
 if(w<=0||h<=0)return;
#ifdef PORTABLE_RF_NATIVE_CANVAS
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(rf_native_canvas){int l=ui_x(x),top=ui_y(y);portable_nova_native_fill(l,top,ui_x(x+w)-l,ui_y(y+h)-top,c);return;}
#endif
#endif
 if(paper){int left=ui_x(x),top=ui_y(y),right=ui_x(x+w),bottom=ui_y(y+h);if(left<0)left=0;if(top<0)top=0;if(right>app->screen_width())right=app->screen_width();if(bottom>app->screen_height())bottom=app->screen_height();if(right>left&&bottom>top){unsigned l=((c>>16&255u)*77u+(c>>8&255u)*150u+(c&255u)*29u)>>8;uint8_t tone=!c?T5_APP_TONE_WHITE:l>185?T5_APP_TONE_BLACK:l>85?T5_APP_TONE_DARK_GRAY:T5_APP_TONE_LIGHT_GRAY;if(app->struct_size>=offsetof(t5_app_api_v1,fill_rounded_rect_tone)+sizeof(app->fill_rounded_rect_tone)&&app->fill_rounded_rect_tone)app->fill_rounded_rect_tone(left,top,right-left,bottom-top,0,tone);else app->fill_rect(left,top,right-left,bottom-top,c!=0);}return;}
#ifdef PORTABLE_NOVA_UI
 portable_nova_fill(x,y,w,h,c);
#else
 x=ui_x(x);y=ui_y(y);if(x<0||y<0||x+w>app->screen_width()||y+h>app->screen_height())return;app->fill_rect(x,y,w,h,c!=0);
#endif
}
static void round_rect(int x,int y,int w,int h,int r,uint32_t c){
#ifdef PORTABLE_RF_NATIVE_CANVAS
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(rf_native_canvas){int l=ui_x(x),top=ui_y(y);int radius=native_plot_page()?r:r*app->screen_width()/240;portable_nova_native_round(l,top,ui_x(x+w)-l,ui_y(y+h)-top,radius,c);return;}
#endif
#endif
 if(paper){fill(x,y,w,h,c);return;}
#ifdef PORTABLE_NOVA_UI
 portable_nova_round(x,y,w,h,r,c);
#else
 (void)r;fill(x,y,w,h,c);
#endif
}
static int text_width(unsigned face,const char *s){
#ifdef PORTABLE_RF_NATIVE_CANVAS
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(rf_native_canvas){int n=portable_nova_measure(native_face(face),s);return native_plot_page()?n:(n*240+app->screen_width()-1)/app->screen_width();}
#endif
#endif
 if(paper&&paper->measure)return (paper->measure(s,face==0)+ui_scale()-1)/ui_scale();
#ifdef PORTABLE_NOVA_UI
 return portable_nova_measure(face,s);
#else
 (void)face;return daily_draw_width(s,1);
#endif
}
static void text(unsigned face,int x,int y,int w,const char *s,uint32_t c){
#ifdef PORTABLE_RF_NATIVE_CANVAS
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(rf_native_canvas){int l=ui_x(x);portable_nova_native_text(native_face(face),l,ui_y(y),ui_x(x+w)-l,s,c);return;}
#endif
#endif
 if(paper&&paper->text){paper->text(ui_x(x),ui_y(y),w*ui_scale(),s,PAPER_TEXT_LITERAL|1u,face==0,c!=0);return;}
#ifdef PORTABLE_NOVA_UI
 portable_nova_text(face,x,y,w,s,c);
#else
 (void)face;(void)c;char clipped[64];unsigned n=(unsigned)(w/6);if(n>=sizeof(clipped))n=sizeof(clipped)-1;unsigned k=0;for(;k<n&&s[k];k++)clipped[k]=s[k];clipped[k]=0;daily_draw_text(app,ui_x(x),ui_y(y),clipped,1);
#endif
}
static void center(unsigned face,int x,int y,int w,const char *s,uint32_t c){int n=text_width(face,s);text(face,x+(n<w?(w-n)/2:0),y,w,s,c);}
/* These are the original baked 15px Rajdhani glyphs, never resized bitmaps. */
#ifdef PORTABLE_RF_NATIVE_CANVAS
static void pill(int x,int y,int w,int h,const char *s,bool selected){if(paper){fill(x,y,w,h,NOVA_WHITE);if(!selected)fill(x+1,y+1,w-2,h-2,0);center(1,x+2,y+(h-15)/2-2,w-4,s,selected?0:NOVA_WHITE);return;}round_rect(x,y,w,h,h/2,selected?NOVA_CYAN:NOVA_DIM);if(!selected)round_rect(x+1,y+1,w-2,h-2,(h-2)/2,0);
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(rf_native_canvas){int l=ui_x(x+2),r=ui_x(x+w-2),top=ui_y(y),bottom=ui_y(y+h),n=portable_nova_measure(1,s);portable_nova_native_text(1,l+(n<r-l?(r-l-n)/2:0),top+(bottom-top-15)/2-2,r-l,s,selected?0x001418u:NOVA_CYAN);return;}
#endif
 center(1,x+2,y+(h-15)/2-2,w-4,s,selected?0x001418u:NOVA_CYAN);}
#else
static void pill(int x,int y,int w,int h,const char *s,bool selected){if(paper){fill(x,y,w,h,NOVA_WHITE);if(!selected)fill(x+1,y+1,w-2,h-2,0);center(1,x+2,y+(h-15)/2-2,w-4,s,selected?0:NOVA_WHITE);return;}round_rect(x,y,w,h,h/2,selected?NOVA_CYAN:NOVA_DIM);if(!selected)round_rect(x+1,y+1,w-2,h-2,(h-2)/2,0);center(1,x+2,y+(h-15)/2-2,w-4,s,selected?0x001418u:NOVA_CYAN);}
#endif
static void line(int x0,int y0,int x1,int y1,uint32_t c){int dx=abs_int(x1-x0),sx=x0<x1?1:-1,dy=-abs_int(y1-y0),sy=y0<y1?1:-1,e=dx+dy;for(;;){fill(x0,y0,1,1,c);if(x0==x1&&y0==y1)break;int e2=2*e;if(e2>=dy){e+=dy;x0+=sx;}if(e2<=dx){e+=dx;y0+=sy;}}}
static void freq_text(unsigned hz,char out[20]){snprintf(out,20,"%u.%03u MHz",hz/1000000u,(hz%1000000u)/1000u);}

static void short_freq(unsigned hz,char out[20]){snprintf(out,20,"%u.%u",hz/1000000u,(hz%1000000u)/100000u);}

static bool optional_contact(void){return app->struct_size>=offsetof(t5_app_api_v1,touch_contact)+sizeof(app->touch_contact)&&app->touch_contact;}
#if defined(PORTABLE_RF_SHARED_CANVAS) && defined(PORTABLE_NATIVE_CUSTODY_FENCE)
#include "PortableNativeCustody.h"
#endif
static void notify(const char *s){
#if defined(PORTABLE_RF_SHARED_CANVAS) && defined(PORTABLE_NATIVE_CUSTODY_FENCE)
 if(portable_adapter_retained()){
  if(rf_bulk)event_files.retained=true;
  return;
 }
#endif
 toast_message=s;toast_until=app->millis()+4200u;dirty=urgent_draw=true;
}

static bool acquire_storage(void);
static void set_page(unsigned next);
static void keyboard_begin(void);
static void clear_analysis(void);
static void refresh_analysis(void);
static void stop(void);
static void pause_capture(void);
static void toggle(void);
void portable_rf_capture_resume(void);
static bool event_keyboard;
static void temporal_observe(void);
static void detect_frequency_labels(void);
static void temporal_suspend(void);
static bool temporal_retained(void);
static bool temporal_exit_blocked(void);
static bool temporal_exit_ready(void);
static void persist(void);
static bool receiver_change(unsigned,int);
static void draw_receiver(void);
static void receiver_tap(int,int);

static void cfa_restore(void);
static const uint32_t*cfa_background(void);
static bool cfa_filter_select(unsigned,const char*);
static void draw_shared(void);
static void shared_tap(int,int);
static void shared_open(unsigned);
static bool shared_back(void);
static void shared_buttons(uint32_t);
static void shared_keyboard_done(void);
static bool shared_keyboard;
static void cfa_arm(void);
static void cfa_begin(void);
static void cfa_save(void);
static bool cfa_unsaved(void);
static bool cfa_has_events(void);
static const char*cfa_name(unsigned,const char*);
static void cfa_retry(void);
static void cfa_discard(void);
static void cfa_forget(unsigned);
static void cfa_rename_event(unsigned,const char*);
static bool cfa_confirm(unsigned,const char*,unsigned);
static bool cfa_save_event(unsigned,const char*,bool);
static void cfa_event_boundary(bool,bool,bool);
static void cfa_apply(void);
#include "rf_signature_app.inc"
#include "rf_temporal_app.inc"
#define CFA_SOURCE 1
#define CFA_RESUME portable_rf_capture_resume
#define CFA_MATCH_REASON RT_RESULT_MATCH
#define CFA_UNKNOWN_REASON RT_RESULT_UNKNOWN
#include "context_fingerprint_app.inc"

static const risc_radio_iq_temporal_api_v1 *rf_timed;
static bool rf_timed_running;
static risc_radio_iq_format_v1 rf_timed_format;
static risc_radio_iq_envelope_v1 rf_envelope[256];
static uint64_t rf_fft_stamp;
static bool rf_services_safe(void){return !rf_bulk||(!uncertain&&!temporal_retained()
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 &&!text_client.retained
#endif
 );}
static void rf_radio_suspended(void){
 if(!rf_bulk)return;
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 /* A typed idle/low-battery suspension consumes foreground capture intent.
  * Background radio restoration must never restart capture on wake. */
 capture_requested=false;
 capture_retry_reset();
#endif
 rf_timed_running=false;running=owned=false;input_waiting=false;signature_suspend();temporal_suspend();dirty=true;
}
bool portable_rf_services_safe(void){return rf_services_safe();}
bool portable_rf_capture_active(void){return capture_requested&&running&&owned&&!uncertain;}
bool portable_rf_suspend(void){
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 if(text_client.retained)return false;
#endif
 bool was_running=running;running=false;input_waiting=false;signature_suspend();temporal_suspend();dirty=true;contact_down=contact_plot=false;
 if(!portable_radio_suspend()){uncertain=true;return false;}uncertain=owned=rf_timed_running=false;if(was_running)message="STOPPED / RF OFF";return true;
}

static void retain(void){waterfall_log("SDR cleanup-unconfirmed; invocation retained");for(;;)runtime->yield_ms(50);}

static void pause_capture(void){if(!portable_rf_suspend()){waterfall_drain();uncertain=false;owned=false;}}

static void stop(void){capture_requested=false;pause_capture();}
void portable_rf_capture_resume(void){if(capture_requested&&!running&&!uncertain&&!temporal_retained())toggle();}
static bool acquire_receiver(void){
 if(!waterfall_policy())return false;
 if(!waterfall_open_radio())return false;
 const risc_radio_iq_extended_api_v1 *api=(const void*)waterfall_radio;
 receiver_extended=waterfall_radio->struct_size>=sizeof(*api)&&api->capabilities&&api->capture_configured;
 rf_timed=risc_radio_iq_temporal(api);
 receiver_caps=(risc_radio_iq_capabilities_v1){.struct_size=sizeof(receiver_caps)};
 if(receiver_extended&&!api->capabilities(waterfall_radio->context,&receiver_caps))receiver_extended=false;
 return true;
}

static bool acquire_storage(void){
 if(storage)return true;
 if(store_acquired)return false;
 store_grant=(risc_runtime_capability_v1){.struct_size=sizeof(store_grant)};
 if(!runtime->acquire("storage.key-value",2,RF_STORAGE_INSTANCE,&store_grant))return false;
 store_acquired=true;
 const risc_key_value_v1 *p=store_grant.api;if(!p||p->api_version!=2||p->struct_size<sizeof(*p)||!p->get||!p->put)return false;storage=p;return true;
}
static void label_key(unsigned slot,char out[16]){snprintf(out,16,"rf_l%u",slot);}
/* Unread records remain authoritative. A failed read is never permission to
 * replace a saved record with launch defaults. Retry only unresolved reads. */
static void reload_storage(void){
 if(!load_errors)return;
 if(!acquire_storage()){store_message="STORAGE UNAVAILABLE";return;}
 uint8_t bytes[RF_PREFERENCES_SIZE];uint32_t n=0;int32_t r;
 if(load_errors&1u){
  rf_preferences loaded=rf_preferences_default();
  r=storage->get(storage->context,"rf_cfg",bytes,sizeof(bytes),&n);
  if(r==RISC_KEY_VALUE_NOT_FOUND || (r==RISC_KEY_VALUE_OK && rf_preferences_decode(&loaded,bytes,n))){prefs=loaded;load_errors&=(uint16_t)~1u;}
 }
 for(unsigned i=0;i<RF_LABEL_MAX;i++)if(load_errors&(2u<<i)){
  char key[16];label_key(i,key);n=0;rf_label loaded=rf_label_default(i);
  r=storage->get(storage->context,key,bytes,sizeof(bytes),&n);
  if(r==RISC_KEY_VALUE_NOT_FOUND || (r==RISC_KEY_VALUE_OK && rf_label_decode(&loaded,bytes,n))){labels[i]=loaded;load_errors&=(uint16_t)~(2u<<i);}
 }
 store_message=load_errors?"SAVED DATA UNREAD / RETRY":pending_save?"UNSAVED CHANGES":NULL;
}
static void restore(void){
 prefs=rf_preferences_default();memset(labels,0,sizeof(labels));
 load_errors=(uint16_t)((1u<<(RF_LABEL_MAX+1u))-1u);reload_storage();
}
static void persist(void){
 storage_discard_confirm=false;
 if(!pending_save)return;
 if(pending_save&load_errors){store_message="RETRY STORAGE FIRST";notify(store_message);return;}
 if(!acquire_storage()){store_message="UNSAVED / NO STORAGE";notify("UNSAVED / NO STORAGE");return;}
 uint8_t bytes[RF_PREFERENCES_SIZE];bool failed=false;
 if(pending_save&1){if(rf_preferences_encode(&prefs,bytes)&&storage->put(storage->context,"rf_cfg",bytes,RF_PREFERENCES_SIZE)==RISC_KEY_VALUE_OK)pending_save&=(uint16_t)~1u;else failed=true;}
 for(unsigned i=0;i<RF_LABEL_MAX;i++)if(pending_save&(2u<<i)){char key[16];label_key(i,key);if(rf_label_encode(&labels[i],bytes)&&storage->put(storage->context,key,bytes,RF_LABEL_RECORD_SIZE)==RISC_KEY_VALUE_OK)pending_save&=(uint16_t)~(2u<<i);else failed=true;}
 if(failed){store_message="SAVE UNCONFIRMED";notify("SAVE UNCONFIRMED");}else store_message=load_errors?"SAVED DATA UNREAD / RETRY":NULL;
}
#ifdef PORTABLE_RF_NATIVE_CANVAS
static void clear_analysis(void){signature_display_reset();memset(history,0,sizeof(history));memset(spec_levels,0,sizeof(spec_levels));memset(fall_levels,0,sizeof(fall_levels));memset(peak_levels,0,sizeof(peak_levels));memset(label_active,0,sizeof(label_active));memset(level_valid,0,sizeof(level_valid));for(unsigned i=0;i<(unsigned)PLOT_W;i++)spec_db[i]=-12000;for(unsigned i=0;i<(unsigned)PLOT_H;i++)fall_db[i]=-12000;history_next=history_count=0;memset(history_times,0,sizeof(history_times));recorded_transform=0;}
#else
static void clear_analysis(void){signature_display_reset();memset(history,0,sizeof(history));memset(spec_levels,0,sizeof(spec_levels));memset(fall_levels,0,sizeof(fall_levels));memset(peak_levels,0,sizeof(peak_levels));memset(label_active,0,sizeof(label_active));memset(level_valid,0,sizeof(level_valid));for(unsigned i=0;i<PLOT_W;i++)spec_db[i]=-12000;for(unsigned i=0;i<(unsigned)PLOT_H;i++)fall_db[i]=-12000;history_next=history_count=0;memset(history_times,0,sizeof(history_times));recorded_transform=0;}
#endif
static void configure_dsp(void){
 dsp_config=(rf_dsp_config){prefs.identity,prefs.low_hz,prefs.high_hz,prefs.fft_size,(rf_dsp_window)prefs.window,prefs.log_frequency,prefs.log_amplitude,prefs.gain_db,prefs.threshold_db};sample_rate=prefs.identity.sample_rate_hz;
 (void)rf_dsp_configure(&spectrum,&dsp_config);clear_analysis();if(cursor_hz<dsp_config.low_hz||cursor_hz>dsp_config.high_hz)cursor_visible=false;
}

static void toggle(void){
 if(running){stop();frozen=false;return;}
 capture_requested=true;
 if(!acquire_receiver()){capture_requested=false;message=waterfall_status==WATERFALL_AIRPLANE?"AIRPLANE MODE":waterfall_status==WATERFALL_NO_POLICY?"RADIO POLICY UNAVAILABLE":"RF UNAVAILABLE / START RETRY";capture_error=true;notify(message);return;}
 if(!receiver_extended){rf_capture_identity defaults=rf_identity_default();if(prefs.fft_size!=256||!rf_identity_equal(&prefs.identity,&defaults)){capture_requested=false;message="LEGACY: 256 / DEFAULT RF ONLY";capture_error=true;notify(message);return;}}
 configure_dsp();(void)rf_dsp_init(&spectrum,&dsp_config);temporal_start();rf_room_reset(&room_tracker);signature_audio.available=false;event_slot=-1;

#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 capture_retry_reset();capture_ok_count=capture_fault_count=0;
#endif
 owned=waterfall_enabled=running=started=true;capture_error=input_waiting=input_gap=frozen=false;last_pcm_at=rendered=app->millis();last_burst_at=0;message=receiver_extended?"NOMINAL RF / UNCALIBRATED":"LEGACY @1 / DEFAULT RF / 256";dirty=true;
}

static void freeze(void){stop();frozen=true;message="FROZEN / RF OFF";dirty=true;}
/* Each real coherent burst independently feeds the fixed canonical detector.
 * Nothing describes unobserved time between scheduled receiver captures. */
static void detect_frequency_labels(void){
 for(unsigned i=0;i<RF_LABEL_MAX;i++){bool before=label_active[i];bool valid=signature_audio.available&&labels[i].present&&rf_label_valid(&labels[i])&&labels[i].frequency_hz>=rf_identity_low_hz(&prefs.identity)&&labels[i].frequency_hz<=rf_identity_high_hz(&prefs.identity);int16_t excess_db=RF_DSP_FLOOR_DB,snr=0;label_active[i]=valid&&rf_background_label(&ambient,&prefs.identity,labels[i].frequency_hz,labels[i].tolerance_hz,labels[i].tolerance_bins,prefs.threshold_db,before,&excess_db,&snr);label_db[i]=excess_db;label_snr[i]=snr;level_valid[i]=valid;if(before!=label_active[i]||(view==2&&label_active[i]))dirty=true;}
}

static void refresh_analysis(void){
 if(!spectrum.has_transform)return;
 uint32_t now=app->millis();
 int selected=signature_filter();const uint32_t*shared_background=cfa_background();const uint32_t *display_amplitude=spectrum.amplitude_q24;
 if(shared_background){signature_prepare_filter(selected);for(unsigned k=0;k<spectrum.config.fft_size;k++)filtered_amplitude[k]=rf_signature_filtered_amplitude(spectrum.amplitude_q24[k],k,spectrum.config.fft_size,signature_display_gains);display_amplitude=filtered_amplitude;}
 rf_dsp_resample_values(&spectrum,display_amplitude,spec_levels,spec_db,PLOT_W);rf_dsp_resample_values(&spectrum,display_amplitude,fall_levels,fall_db,PLOT_H);
#ifdef PORTABLE_RF_NATIVE_CANVAS
 for(unsigned i=0;i<(unsigned)PLOT_W;i++){unsigned decay=peak_levels[i]>196?peak_levels[i]-196:0;peak_levels[i]=spec_levels[i]>decay?spec_levels[i]:(uint16_t)decay;}
 for(unsigned y=0;y<(unsigned)HISTORY_H;y++){
  unsigned row=HISTORY_H>1?y*(unsigned)(PLOT_H-1)/(unsigned)(HISTORY_H-1):0;
  history[history_next][y]=(uint8_t)((uint32_t)fall_levels[row]*255/32767);
 }
 history_times[history_next]=burst_at;history_next=(history_next+1)%RF_HISTORY_COLUMNS;if(history_count<RF_HISTORY_COLUMNS)history_count++;
#else
 for(unsigned i=0;i<PLOT_W;i++){unsigned decay=peak_levels[i]>196?peak_levels[i]-196:0;peak_levels[i]=spec_levels[i]>decay?spec_levels[i]:(uint16_t)decay;}
 for(unsigned y=0;y<(unsigned)PLOT_H;y++)history[history_next][y]=(uint8_t)((uint32_t)fall_levels[y]*255/32767);
 history_times[history_next]=burst_at;history_next=(history_next+1)%PLOT_W;if(history_count<PLOT_W)history_count++;
#endif

 signature_display_reset();recorded_transform=spectrum.transforms;rendered=now;dirty=true;
}
static void capture_discontinuity(bool lost_input){
 signature_suspend();signature_display_reset();temporal_suspend();temporal_reset_context();if(lost_input){rf_background_reset(&ambient);rf_room_reset(&room_tracker);}else rf_background_interrupt(&ambient);event_slot=-1;event_match.complete=false;memset(label_active,0,sizeof(label_active));memset(level_valid,0,sizeof(level_valid));input_gap=true;dirty=true;
}

static void capture(void){
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 if(!capture_requested||!running||!owned||uncertain||waterfall_uncertain)return;
#endif
 uint32_t now=app->millis();
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 /* Leave input polling live; recheck policy before each actual retry. Unsigned
  * elapsed time handles millis wrap, including a zero-valued timestamp. */
 if(capture_retry_delay&&(uint32_t)(now-capture_retry_at)<capture_retry_delay)return;
#endif
 if(last_burst_at&&(uint32_t)(now-last_burst_at)<FRAME_MS)return;
 if(!waterfall_policy()){unsigned reason=waterfall_status;stop();message=reason==WATERFALL_AIRPLANE?"AIRPLANE MODE":"RADIO POLICY UNAVAILABLE";capture_error=true;return;}
 unsigned count=prefs.fft_size;waterfall_capture_pairs=count;int result;const risc_radio_iq_extended_api_v1 *extended=(const void*)waterfall_radio;
 risc_radio_iq_settings_v1 settings={sizeof(settings),prefs.identity.lo_hz,prefs.identity.sample_rate_hz,prefs.identity.width_hz,prefs.identity.raw_gain,prefs.identity.rf_gain,prefs.identity.bb_gain,prefs.identity.filter,{prefs.identity.dc[0],prefs.identity.dc[1],prefs.identity.dc[2],prefs.identity.dc[3]},prefs.identity.iq_correction};
 risc_radio_iq_format_v1 format={.struct_size=sizeof(format)};
 if(!trace_capture_seen)waterfall_log("SDR capture begin");
 burst_at=app->millis();burst_gap=true; /* Every independent burst leaves unobserved RF time. */
 if(rf_timed){
  if(!rf_timed_running){rf_timed_format=(risc_radio_iq_format_v1){.struct_size=sizeof(rf_timed_format)};result=rf_timed->start_envelope(waterfall_radio->context,&settings,1000,&rf_timed_format);if(!result){rf_timed_running=true;rf_fft_stamp=0;}}else result=RISC_RADIO_IQ_OK;
  if(!result){
   format=rf_timed_format;format.pair_count=count;
   if(prefs.identity.lo_hz!=format.center_hz){prefs.identity.lo_hz=format.center_hz;cfa_begin();}
   for(unsigned batch=0;batch<16;batch++){uint32_t n=0,dropped=0;result=rf_timed->read_envelope(waterfall_radio->context,rf_envelope,256,&n,&dropped);if(result)break;for(unsigned j=0;j<n;j++)cfa_envelope(&rf_envelope[j]);if(n<256)break;}
   uint64_t stamp=0;if(!result)result=rf_timed->latest_iq(waterfall_radio->context,burst_pairs,count,&stamp);
   if(result==RISC_RADIO_IQ_BUSY||(!result&&stamp==rf_fft_stamp))return;
   if(!result){rf_fft_stamp=stamp;burst_at=(uint32_t)(stamp/1000u);burst_gap=false;}
  }
 }
 else if(receiver_extended){if(!trace_capture_seen&&extended->capture_configured_traced)result=extended->capture_configured_traced(waterfall_radio->context,burst_pairs,count,&settings,&format,waterfall_trace_stage,NULL);else result=extended->capture_configured(waterfall_radio->context,burst_pairs,count,&settings,&format);}
 else{const risc_radio_iq_diagnostics_api_v1 *legacy=(const void*)waterfall_radio;if(!trace_capture_seen&&waterfall_radio->struct_size>=sizeof(*legacy)&&legacy->capture_burst_traced)result=legacy->capture_burst_traced(waterfall_radio->context,burst_pairs,count,waterfall_trace_stage,NULL);else result=waterfall_radio->capture_burst(waterfall_radio->context,burst_pairs,count);}
 last_burst_at=burst_at;
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 if(result!=RISC_RADIO_IQ_OK){if(capture_fault_count<UINT32_MAX)++capture_fault_count;}
#endif
 if(result==RISC_RADIO_IQ_CLEANUP_RETAINED){waterfall_uncertain=uncertain=true;running=waterfall_enabled=false;waterfall_log("SDR cleanup ok=0 retained=1");waterfall_drain();uncertain=owned=false;capture_error=true;message="CLEANUP RECOVERED / START";dirty=true;return;}
 waterfall_trace_capture(result);waterfall_status=(unsigned)result;
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 if(result!=RISC_RADIO_IQ_OK){
  if(capture_fault_count<UINT32_MAX)++capture_fault_count;
  if(rf_timed_running){pause_capture();if(uncertain)return;capture_requested=running=owned=true;}
  capture_error=true;capture_discontinuity(true);
  if(capture_retryable(result)&&capture_retries<RF_CAPTURE_RETRY_LIMIT){
   capture_retry_delay=RF_CAPTURE_RETRY_BASE_MS<<capture_retries;++capture_retries;capture_retry_at=app->millis();
   input_waiting=true;message=result==RISC_RADIO_IQ_BUSY?"RADIO BUSY / RETRYING":"RF INPUT / RETRYING";
   capture_recovery_log("retry",result);return;
  }
  capture_recovery_log("stopped",result);stop();waterfall_status=(unsigned)result;
  message=result==RISC_RADIO_IQ_BUSY?"RADIO BUSY / START RETRY":"CAPTURE FAILED / START RETRY";dirty=true;return;
 }
#else
 if(result!=RISC_RADIO_IQ_OK){running=waterfall_enabled=capture_requested=false;capture_error=true;capture_discontinuity(true);message=result==RISC_RADIO_IQ_BUSY?"RADIO BUSY / START RETRY":"CAPTURE FAILED / START RETRY";dirty=true;return;}
#endif

 if(receiver_extended&&(format.struct_size<sizeof(format)||format.component_bits!=10u||format.component_full_scale!=512u||format.pair_count!=count||format.sample_rate_hz!=prefs.identity.sample_rate_hz||format.bandwidth_hz!=prefs.identity.width_hz||format.sample_format!=RISC_RADIO_IQ_FORMAT_S10_I0_Q10||!(format.flags&RISC_RADIO_IQ_FLAG_COHERENT_BURST))){stop();capture_error=true;message="INCOMPATIBLE CAPTURE FORMAT";dirty=true;return;}
 rf_capture_identity identity=prefs.identity;if(receiver_extended)identity.lo_hz=format.center_hz;
 if(!rf_identity_equal(&identity,&prefs.identity)){/* Quantized nominal LO defines compatibility; live calibration values do not. */prefs.identity=identity;prefs.low_hz=rf_identity_low_hz(&identity);prefs.high_hz=rf_identity_high_hz(&identity);bool empty=true;for(unsigned i=0;i<8;i++)if(event_library.labels[i].present)empty=false;if(empty&&!event_files.exists)event_library.identity=identity;configure_dsp();temporal_start();rf_room_reset(&room_tracker);pending_save|=1;}
 if(!rf_signature_burst(&signature_audio,&identity,burst_pairs,count)||!rf_dsp_burst(&spectrum,burst_pairs,count)){stop();capture_error=true;message="INVALID COHERENT BURST";dirty=true;return;}
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 if(capture_ok_count<UINT32_MAX)++capture_ok_count;
 if(capture_retries){capture_recovery_log("recovered",result);capture_retry_reset();message=receiver_extended?"NOMINAL RF / UNCALIBRATED":"LEGACY @1 / DEFAULT RF / 256";}
#endif
 if(!rf_timed_running)cfa_iq(burst_pairs,count,identity.sample_rate_hz,burst_at);else cfa_observe();
 input_waiting=input_gap=capture_error=false;signature_observe();cfa_apply();refresh_analysis();
}


typedef struct {uint8_t at;uint32_t color;} color_stop;
static void build_palette(void){
 static const color_stop nova[]={{0,0},{56,0x051e38},{128,0x0e8ea3},{191,0x19e3ff},{230,0xffd24a},{255,0xffffff}};
 static const color_stop inferno[]={{0,0x000004},{36,0x1b0c42},{71,0x57106e},{107,0x8a226a},{143,0xbc3754},{179,0xe55c30},{214,0xfb9b06},{235,0xf6d746},{255,0xfcffa4}};
 static const color_stop viridis[]={{0,0x440154},{28,0x482878},{56,0x3e4a89},{84,0x31688e},{112,0x26828e},{140,0x1f9e89},{168,0x35b779},{196,0x6dcd59},{224,0xb4de2c},{255,0xfde725}};
 static const color_stop gray[]={{0,0},{255,0xffffff}};
 static const color_stop jet[]={{0,0x00007f},{32,0x0000ff},{96,0x00ffff},{159,0xffff00},{223,0xff0000},{255,0x7f0000}};
 const color_stop *sets[]={nova,inferno,viridis,gray,jet};const unsigned counts[]={6,9,10,2,6};const color_stop *s=sets[prefs.palette];unsigned count=counts[prefs.palette],part=1;
 for(unsigned i=0;i<256;i++){while(part+1<count&&i>s[part].at)part++;unsigned span=s[part].at-s[part-1].at,a=i-s[part-1].at;uint32_t c=0;for(unsigned shift=0;shift<=16;shift+=8){unsigned lo=(s[part-1].color>>shift)&255,hi=(s[part].color>>shift)&255;unsigned v=(lo*(span-a)+hi*a)/span;c|=v<<shift;}palette[i]=c;}
}
static void draw_gear(void){
#ifdef PORTABLE_RF_NATIVE_CANVAS
 int offset=header_x(213)-213;
 round_rect(213+offset,14,24,24,12,NOVA_DIM);round_rect(214+offset,15,22,22,11,0);round_rect(220+offset,21,10,10,5,NOVA_CYAN);round_rect(222+offset,23,6,6,3,0);
 for(unsigned i=0;i<4;i++){int x=i==0?224:i==1?233:i==2?224:215,y=i==0?17:i==1?25:i==2?33:25;fill(x+offset,y,3,3,NOVA_CYAN);}
#else
 round_rect(213,14,24,24,12,NOVA_DIM);round_rect(214,15,22,22,11,0);round_rect(220,21,10,10,5,NOVA_CYAN);round_rect(222,23,6,6,3,0);
 for(unsigned i=0;i<4;i++){int x=i==0?224:i==1?233:i==2?224:215,y=i==0?17:i==1?25:i==2?33:25;fill(x,y,3,3,NOVA_CYAN);}
#endif
}
static void tab(int x,int width,const char *name,bool selected){
 if(paper){pill(x,14,width,24,name,selected);return;}
 round_rect(x,14,width,24,12,selected?NOVA_CYAN:NOVA_DIM);if(!selected)round_rect(x+1,15,width-2,22,11,0);unsigned face=0;while(face<2&&text_width(face,name)>width-6)++face;center(face,x+3,17,width-6,name,selected?0x001418u:NOVA_CYAN);
}
static void draw_tabs(void){
#ifdef PORTABLE_RF_NATIVE_CANVAS
 tab(header_x(4),header_x(55)-header_x(4),"SPEC",view==0);tab(header_x(58),header_x(108)-header_x(58),"FALL",view==1);tab(header_x(111),header_x(185)-header_x(111),"MONITOR",view==2);
 if(view!=2){int offset=header_x(188)-188;round_rect(188+offset,14,22,24,11,prefs.show_labels?NOVA_CYAN:NOVA_DIM);if(!prefs.show_labels)round_rect(189+offset,15,20,22,10,0);uint32_t c=prefs.show_labels?0x001418u:NOVA_CYAN;line(193+offset,20,201+offset,20,c);line(201+offset,20,206+offset,26,c);line(206+offset,26,200+offset,32,c);line(200+offset,32,193+offset,25,c);line(193+offset,25,193+offset,20,c);fill(195+offset,22,2,2,c);}
#else
 tab(4,51,"SPEC",view==0);tab(58,50,"FALL",view==1);tab(111,74,"MONITOR",view==2);
 if(view!=2){round_rect(188,14,22,24,11,prefs.show_labels?NOVA_CYAN:NOVA_DIM);if(!prefs.show_labels)round_rect(189,15,20,22,10,0);uint32_t c=prefs.show_labels?0x001418u:NOVA_CYAN;line(193,20,201,20,c);line(201,20,206,26,c);line(206,26,200,32,c);line(200,32,193,25,c);line(193,25,193,20,c);fill(195,22,2,2,c);}
#endif
 draw_gear();
}
static void draw_axes(bool waterfall,bool foreground){
 unsigned last=0;bool have=false;int last_right=-10;unsigned dimension=waterfall?PLOT_H:PLOT_W;
 for(unsigned i=0;i<6u;i++){
  unsigned f=rf_dsp_frequency_at(&dsp_config,i,6);
  unsigned p=rf_dsp_column_at(&dsp_config,f,dimension);if(waterfall&&have&&p-last<19u)continue;last=p;have=true;
  char name[20];short_freq(f,name);
  if(waterfall){for(int x=0;x<PLOT_W;x+=4)fill(PLOT_X+x,PLOT_Y+(int)p,2,1,NOVA_DIM);text(1,PLOT_X+2,PLOT_Y+clamp_int((int)p-6,0,PLOT_H-16),42,name,0x9fb4bb);}
  else{if(!foreground)fill(PLOT_X+(int)p,PLOT_Y,1,PLOT_H,NOVA_LINE);else{int tw=text_width(1,name),tx=clamp_int((int)p-tw/2,0,PLOT_W-tw);char end_name[20];short_freq(dsp_config.high_hz,end_name);int end_left=PLOT_W-text_width(1,end_name);if(tx>=last_right+5&&(f==dsp_config.high_hz||tx+tw+5<=end_left)){text(1,PLOT_X+tx,PLOT_Y+PLOT_H-16,tw,name,NOVA_CAP);last_right=tx+tw;}}}
 }
 if(!waterfall){for(unsigned i=0;i<5;i++){int y;char name[12];if(prefs.log_amplitude){int db=-(int)i*20;y=PLOT_Y+PLOT_H-(db+90)*PLOT_H/90;snprintf(name,sizeof(name),"%d",db);}else{if(i==4)continue;unsigned pct=100-i*25;y=PLOT_Y+PLOT_H-(int)pct*PLOT_H/100;snprintf(name,sizeof(name),"%u%%",pct);}y=clamp_int(y,PLOT_Y,PLOT_Y+PLOT_H-1);if(!foreground)fill(PLOT_X,y,PLOT_W,1,NOVA_LINE);else text(1,PLOT_X+2,clamp_int(y-16,PLOT_Y,PLOT_Y+PLOT_H-33),39,name,0x73949b);}}
}
/* Hit geometry derives from the current cursor/model, even when the last
 * submitted image is still busy. No pixels or frame completion are consulted. */
static void cursor_layout(char caption[40]){
 pill_w=pill_h=0;caption[0]=0;
 if(!cursor_visible||page!=PAGE_MAIN||!started||view>=2)return;
 int p=(int)rf_dsp_column_at(&dsp_config,cursor_hz,view==1?PLOT_H:PLOT_W);
 int db=view==1?fall_db[p]:spec_db[p];char f[20];freq_text(cursor_hz,f);
 snprintf(caption,40,"%s %d dBFS",f,db/100);
 pill_w=clamp_int(text_width(1,caption)+16,112,PLOT_W-4);pill_h=28;
 pill_x=view==1?PLOT_X+PLOT_W-pill_w-6:PLOT_X+clamp_int(p-pill_w/2,2,PLOT_W-pill_w-2);
 pill_y=view==1?PLOT_Y+clamp_int(p<38?p+8:p-36,2,PLOT_H-30):PLOT_Y+4;
}
#ifdef PORTABLE_RF_NATIVE_CANVAS
/* Context status owns a separate strip on the native canvas. Its background
 * and glyph bounds never intersect the data/axis rectangle. Paper is unchanged. */
static void draw_context_status(void){
 int x=PLOT_X+(rf_native_canvas?2:5),y=PLOT_Y+PLOT_H+(rf_native_canvas?1:-55);
 int width=rf_native_canvas?PLOT_W-4:218;char detected[48];
 if(cfa_room.slot>=0)snprintf(detected,sizeof(detected),"ROOM %.16s %u%%",cfa_name(CF_ROOM,"UNKNOWN"),(unsigned)(cfa_room.confidence*100.f));else snprintf(detected,sizeof(detected),"ROOM UNKNOWN");
 fill(x,y,width,17,0);text(1,x+2,y,width-4,detected,NOVA_WHITE);
 bool recognized=cfa_event.slot>=0;
 if(recognized)snprintf(detected,sizeof(detected),"EVENT %.16s %u%%",cfa_name(CF_EVENT,"UNKNOWN"),(unsigned)(cfa_event.confidence*100.f));
 else if(rf_native_canvas&&event_slot>=0&&!event_match.complete){snprintf(detected,sizeof(detected),"EVENT %.16s %u%%",signatures[event_slot].name,event_confidence);recognized=true;}
 else snprintf(detected,sizeof(detected),"EVENT UNKNOWN");
 fill(x,y+18,width,17,0);text(1,x+2,y+18,width-4,detected,recognized?0x3dff9au:NOVA_CAP);
}
#endif
static void draw_plot(void){
#ifdef PORTABLE_RF_NATIVE_CANVAS
 if(view==1){
  /* Time is a 228-burst window on every screen. Native columns map directly to
   * retained samples; frequency rows are sampled separately from the FFT. */
  for(int x=0;x<PLOT_W;x++){
   unsigned age=(unsigned)(PLOT_W-1-x)*RF_HISTORY_COLUMNS/(unsigned)PLOT_W;
   if(age>=history_count)continue;
   unsigned source=(history_next+RF_HISTORY_COLUMNS-1u-age)%RF_HISTORY_COLUMNS;
   unsigned alpha=x<12?(unsigned)x*255/12:x>PLOT_W-13?(unsigned)(PLOT_W-1-x)*255/12:255;
   for(int y=0;y<PLOT_H;y++){
    unsigned row=PLOT_H>1?(unsigned)y*(unsigned)(HISTORY_H-1)/(unsigned)(PLOT_H-1):0;
    fill(PLOT_X+x,PLOT_Y+y,1,1,fade(palette[history[source][row]],alpha));
   }
  }
  draw_axes(true,true);char span[48];unsigned first=(history_next+RF_HISTORY_COLUMNS-history_count)%RF_HISTORY_COLUMNS,last=(history_next+RF_HISTORY_COLUMNS-1u)%RF_HISTORY_COLUMNS;uint32_t elapsed=history_count>1?history_times[last]-history_times[first]:0;snprintf(span,sizeof(span),"%u BURSTS / %" PRIu32 ".%" PRIu32 " s",history_count,elapsed/1000u,elapsed%1000u/100u);char high_name[20];short_freq(dsp_config.high_hz,high_name);int span_left=text_width(1,high_name)+10;fill(PLOT_X+span_left,PLOT_Y+PLOT_H-18,PLOT_W-span_left,18,0);text(1,PLOT_X+span_left+2,PLOT_Y+PLOT_H-18,PLOT_W-span_left-4,span,NOVA_CAP);
 }
#else
 if(view==1){for(unsigned x=0;x<history_count;x++){unsigned source=(history_next+PLOT_W-history_count+x)%PLOT_W;unsigned at=PLOT_W-history_count+x;unsigned alpha=at<12?at*255/12:at>PLOT_W-13?(PLOT_W-1-at)*255/12:255;for(unsigned y=0;y<(unsigned)PLOT_H;y++)fill(PLOT_X+(int)at,PLOT_Y+(int)y,1,1,fade(palette[history[source][y]],alpha));}draw_axes(true,true);char span[48];unsigned first=(history_next+PLOT_W-history_count)%PLOT_W,last=(history_next+PLOT_W-1u)%PLOT_W;uint32_t elapsed=history_count>1?history_times[last]-history_times[first]:0;snprintf(span,sizeof(span),"%u BURSTS / %u.%u s",history_count,elapsed/1000u,elapsed%1000u/100u);char high_name[20];short_freq(dsp_config.high_hz,high_name);int span_left=text_width(1,high_name)+10;fill(PLOT_X+span_left,PLOT_Y+PLOT_H-18,PLOT_W-span_left,18,0);text(1,PLOT_X+span_left+2,PLOT_Y+PLOT_H-18,PLOT_W-span_left-4,span,NOVA_CAP);}
#endif
 else{
  draw_axes(false,false);text(1,PLOT_X+48,PLOT_Y+1,48,"dBFS",NOVA_CAP);int prev_y=PLOT_Y+PLOT_H-1,prev_peak=prev_y;
  for(int x=0;x<PLOT_W;x++){int y=PLOT_Y+PLOT_H-1-(int)((uint32_t)spec_levels[x]*(PLOT_H-1)/32767),peak_y=PLOT_Y+PLOT_H-1-(int)((uint32_t)peak_levels[x]*(PLOT_H-1)/32767);
   for(int fy=y+1;fy<PLOT_Y+PLOT_H-17;fy++)fill(PLOT_X+x,fy,1,1,fade(NOVA_CYAN,(unsigned)(PLOT_Y+PLOT_H-fy)*140/PLOT_H));
   if(x){line(PLOT_X+x-1,prev_peak,PLOT_X+x,peak_y,paper?NOVA_DIM:0x8c7429);line(PLOT_X+x-1,prev_y,PLOT_X+x,y,paper?NOVA_WHITE:NOVA_CYAN);}prev_y=y;prev_peak=peak_y;
  }
  fill(PLOT_X,PLOT_Y+PLOT_H-17,PLOT_W,17,0);draw_axes(false,true);
 }
 if(prefs.show_labels)for(unsigned i=0;i<RF_LABEL_MAX;i++){
  rf_label *l=&labels[i];if(!l->present||l->frequency_hz<(dsp_config.log_frequency&&dsp_config.low_hz<10?10:dsp_config.low_hz)||l->frequency_hz>dsp_config.high_hz)continue;
  int p=(int)rf_dsp_column_at(&dsp_config,l->frequency_hz,view==1?PLOT_H:PLOT_W);uint32_t color=label_active[i]?label_colors[l->color]:fade(label_colors[l->color],102);
  int limit=view==1?PLOT_W:PLOT_H-18;for(int k=0;k<limit;k+=6){if(view==1)fill(PLOT_X+k,PLOT_Y+p,3,1,color);else fill(PLOT_X+p,PLOT_Y+k,1,3,color);}
  for(int k=0;k<5;k++)if(view==1)fill(PLOT_X+k,PLOT_Y+clamp_int(p-4+k,0,PLOT_H-1),1,clamp_int(9-2*k,1,PLOT_H-clamp_int(p-4+k,0,PLOT_H-1)),color);else fill(PLOT_X+clamp_int(p-4+k,0,PLOT_W-1),PLOT_Y+k,clamp_int(9-2*k,1,PLOT_W-clamp_int(p-4+k,0,PLOT_W-1)),1,color);
  if(label_active[i]){int y=view==1?PLOT_Y+clamp_int(p-18,1,PLOT_H-17):PLOT_Y+20+(int)(i%3)*17;int tw=text_width(1,l->name);if(tw>132)tw=132;int x=view==1?PLOT_X+PLOT_W-8-tw:PLOT_X+clamp_int(p>PLOT_W-90?p-4-tw:p+4,0,PLOT_W-tw);fill(x,y,tw,17,0);text(1,x,y,tw,l->name,color);}
 }
 pill_w=pill_h=0;
#ifdef PORTABLE_RF_NATIVE_CANVAS
 if(!rf_native_canvas&&event_slot>=0&&!event_match.complete){char event_name[32];snprintf(event_name,sizeof(event_name),"%.16s %u%%",signatures[event_slot].name,event_confidence);fill(PLOT_X+35,PLOT_Y+PLOT_H-37,190,18,0);text(1,PLOT_X+37,PLOT_Y+PLOT_H-37,185,event_name,0x3dff9au);}
 draw_context_status();
#else
 if(event_slot>=0&&!event_match.complete){char event_name[32];snprintf(event_name,sizeof(event_name),"%.16s %u%%",signatures[event_slot].name,event_confidence);fill(PLOT_X+35,PLOT_Y+PLOT_H-37,190,18,0);text(1,PLOT_X+37,PLOT_Y+PLOT_H-37,185,event_name,0x3dff9au);}
 char detected[48];
 if(cfa_room.slot>=0)snprintf(detected,sizeof(detected),"ROOM %.16s %u%%",cfa_name(CF_ROOM,"UNKNOWN"),(unsigned)(cfa_room.confidence*100.f));else snprintf(detected,sizeof(detected),"ROOM UNKNOWN");
 fill(PLOT_X+5,PLOT_Y+PLOT_H-55,218,17,0);text(1,PLOT_X+7,PLOT_Y+PLOT_H-55,214,detected,NOVA_WHITE);
 if(cfa_event.slot>=0)snprintf(detected,sizeof(detected),"EVENT %.16s %u%%",cfa_name(CF_EVENT,"UNKNOWN"),(unsigned)(cfa_event.confidence*100.f));else snprintf(detected,sizeof(detected),"EVENT UNKNOWN");
 fill(PLOT_X+5,PLOT_Y+PLOT_H-37,218,17,0);text(1,PLOT_X+7,PLOT_Y+PLOT_H-37,214,detected,cfa_event.slot>=0?0x3dff9au:NOVA_CAP);
#endif
 if(cfa_background())text(1,PLOT_X+112,PLOT_Y+1,113,"BG FILTER",0xffd24au);
 if(cursor_visible){int p=(int)rf_dsp_column_at(&dsp_config,cursor_hz,view==1?PLOT_H:PLOT_W);char caption[40];cursor_layout(caption);
  if(view==1)fill(PLOT_X,PLOT_Y+p,PLOT_W,1,NOVA_WHITE);else fill(PLOT_X+p,PLOT_Y,1,PLOT_H-18,NOVA_WHITE);
  int px=view==1?PLOT_X+PLOT_W-9:PLOT_X+p,py=view==1?PLOT_Y+p:PLOT_Y+PLOT_H-1-(int)((uint32_t)spec_levels[p]*(PLOT_H-1)/32767);round_rect(px-4,py-4,9,9,4,NOVA_CYAN);round_rect(px-2,py-2,5,5,2,NOVA_WHITE);
  round_rect(pill_x,pill_y,pill_w,pill_h,13,NOVA_CYAN);round_rect(pill_x+1,pill_y+1,pill_w-2,pill_h-2,12,0);center(1,pill_x+5,pill_y+5,pill_w-10,caption,NOVA_CYAN);
 }
}
static unsigned saved_count(void){unsigned n=0;for(unsigned i=0;i<RF_LABEL_MAX;i++)n+=labels[i].present;return n;}
static unsigned ordered_labels(unsigned order[8]){
 unsigned n=0;for(unsigned i=0;i<RF_LABEL_MAX;i++)if(labels[i].present)order[n++]=i;
 for(unsigned i=1;i<n;i++){unsigned key=order[i],j=i;while(j&&labels[order[j-1]].frequency_hz>labels[key].frequency_hz){order[j]=order[j-1];j--;}order[j]=key;}return n;
}
typedef struct {const char *name;uint32_t color;unsigned confidence;int16_t amplitude_db;uint8_t kind;} monitor_item;
enum {MONITOR_EVENT=1,MONITOR_LABEL=2,MONITOR_UNCLASSIFIED=3,MONITOR_CANDIDATE=4};
static unsigned monitor_label_confidence(unsigned slot){
 int snr=label_snr[slot];if(snr<=0)return 0;unsigned confidence=(unsigned)snr/12u;return confidence>100u?100u:confidence;
}
static int16_t monitor_scene_db(void){return rf_background_db(rf_signature_total(ambient.raw));}
static unsigned monitor_room_count(void){unsigned n=0;for(unsigned i=0;i<CF_PROFILES;i++)n+=cfa_bank.profiles[i].kind==CF_ROOM;return n;}
static unsigned monitor_items(monitor_item items[17]){
 unsigned n=0,temporal=0;
 if(cfa_event.slot>=0){items[n++]=(monitor_item){cfa_bank.profiles[cfa_event.slot].name,0x3dff9au,(unsigned)(cfa_event.confidence*100.f),0,MONITOR_EVENT};temporal=1;}
 if(!temporal&&event_match.complete)for(unsigned i=0;i<RT_LABELS;i++)if(event_library.labels[i].present&&event_match.positive[i]>=RT_MATCH_MIN&&((event_match.reason==RT_RESULT_MATCH&&event_match.selected==(int)i)||event_match.negative[i]+60u<event_match.positive[i])&&(event_match.selected<0||event_match.selected==(int)i)){
  bool confirmed=event_match.reason==RT_RESULT_MATCH&&event_match.selected==(int)i;
  items[n++]=(monitor_item){event_library.labels[i].name,confirmed?0x3dff9au:0xffd24au,event_match.positive[i]/10u,event_match.query.peak_db,confirmed?MONITOR_EVENT:MONITOR_CANDIDATE};temporal++;
 }
 if(!temporal&&event_slot>=0&&event_slot<(int)RF_SIGNATURE_SLOTS&&signatures[event_slot].kind==RF_SIGNATURE_EVENT){
  items[n++]=(monitor_item){signatures[event_slot].name,0x3dff9au,event_confidence,rf_background_db(rf_signature_total(foreground_power)),MONITOR_EVENT};
 }
 for(unsigned i=0;i<RF_LABEL_MAX;i++)if(labels[i].present&&label_active[i]){
  items[n++]=(monitor_item){labels[i].name,label_colors[labels[i].color],monitor_label_confidence(i),label_db[i],MONITOR_LABEL};
 }
 if(!n&&running&&!input_waiting&&ambient.ready&&ambient.foreground&&rf_background_db(rf_signature_total(foreground_power))>=prefs.threshold_db*100)items[n++]=(monitor_item){"UNCLASSIFIED RF",NOVA_CAP,0,rf_background_db(rf_signature_total(foreground_power)),MONITOR_UNCLASSIFIED};
 for(unsigned i=1;i<n;i++){monitor_item key=items[i];unsigned j=i;while(j&&(items[j-1].confidence<key.confidence||(items[j-1].confidence==key.confidence&&items[j-1].amplitude_db<key.amplitude_db))){items[j]=items[j-1];j--;}items[j]=key;}
 return n;
}
/* Resolve the visible list before presentation or input. A denied frame must
 * not retain an obsolete origin after detections or saved labels disappear. */
static void normalize_monitor(void){
 if(page!=PAGE_MAIN||view!=2)return;
 unsigned n,rows=lab_edit?2u:3u;
 if(lab_edit)n=saved_count();else{monitor_item items[17];n=monitor_items(items);}
 if(list_scroll>=n){unsigned next=n>rows?n-rows:0;if(list_scroll!=next){list_scroll=next;dirty=true;}}
}
static void draw_monitor(void){
 if(lab_edit){
  unsigned order[8],n=ordered_labels(order);char header[40];text(0,20,46,143,"EDIT LABELS",NOVA_CYAN);if(pending_save)snprintf(header,sizeof(header),"UNSAVED CHANGES");else snprintf(header,sizeof(header),"%u SAVED",saved_count());text(1,20,64,145,header,NOVA_CAP);pill(166,48,54,28,"DONE",false);fill(20,84,200,1,NOVA_DIM);
  if(!n){center(1,20,112,200,"NO LABELS SAVED",NOVA_CAP);center(1,20,133,200,"DRAG A FREQUENCY LINE",NOVA_CAP);center(1,20,154,200,"THEN TAP ITS PILL TO NAME",NOVA_CAP);}
  for(unsigned row=0;row<2&&row+list_scroll<n;row++){unsigned slot=order[row+list_scroll];rf_label *l=&labels[slot];int y=88+(int)row*55;uint32_t color=label_colors[l->color];fill(20,y,2,50,color);text(1,30,y,152,l->name,NOVA_WHITE);char frequency[20];freq_text(l->frequency_hz,frequency);text(1,30,y+20,117,frequency,NOVA_CAP);pill(184,y+4,32,32,"X",false);fill(30,y+51,190,1,NOVA_LINE);}
  if(n>2){pill(21,204,44,24,"<",false);char count[24];snprintf(count,sizeof(count),"%u-%u / %u",list_scroll+1,list_scroll+2<n?list_scroll+2:n,n);center(1,66,207,108,count,NOVA_CAP);pill(176,204,44,24,">",false);}return;
 }
 monitor_item items[17];unsigned n=monitor_items(items),rooms=monitor_room_count();char header[48],room_detail[48];text(0,20,46,143,"MONITOR",NOVA_CYAN);
 if(!running)snprintf(header,sizeof(header),"%s / LAST CONTEXT",frozen?"FROZEN":"STOPPED");else if(!ambient.ready)snprintf(header,sizeof(header),"LEARNING ROOM / %u%%",ambient.frames*100u/RF_BG_WARMUP);else if(event_match.complete&&event_match.reason==RT_RESULT_AMBIGUOUS)snprintf(header,sizeof(header),"EVENT / AMBIGUOUS");else if(event_match.complete&&event_match.reason==RT_RESULT_NEGATIVE)snprintf(header,sizeof(header),"EVENT / NONMATCH");else snprintf(header,sizeof(header),"%u ACTIVE ITEM%s%s",n,n==1?"":"S",event_neural_used&&event_match.complete?" / NEURAL":"");
 text(1,20,64,145,header,NOVA_CAP);pill(166,48,54,28,"EDIT",false);fill(20,84,200,1,NOVA_DIM);
 text(1,20,89,38,"ROOM",NOVA_CAP);bool verifying=room_tracker.candidate>=0&&room_tracker.candidate!=room_tracker.selected;bool holding=room_tracker.selected>=0&&(room_tracker.misses||room_tracker.ambiguous);int room=verifying?room_tracker.candidate:room_tracker.selected;
 const char *room_name=cfa_name(1,!rooms?"NO ROOM SAMPLES":!ambient.ready?"LEARNING...":room>=0&&room<(int)RF_SIGNATURE_SLOTS&&signatures[room].kind==RF_SIGNATURE_ROOM?cfa_name(1,signatures[room].name):room_tracker.ambiguous?"AMBIGUOUS":"UNKNOWN");
 text(0,62,88,158,room_name,room>=0?NOVA_WHITE:NOVA_TEXT);
 if(cfa_room.slot>=0)snprintf(room_detail,sizeof(room_detail),"MATCH %u%% / SHARED ROOM",(unsigned)(cfa_room.confidence*100.f));
 else if(!rooms)snprintf(room_detail,sizeof(room_detail),"CAPTURE ROOM IN CONTROLS > SAMPLES");
 else if(!ambient.ready)snprintf(room_detail,sizeof(room_detail),"RAW ROOM PROFILE / WAIT FOR BASELINE");
 else if(room>=0&&holding)snprintf(room_detail,sizeof(room_detail),"HOLD / %s",room_tracker.ambiguous?"SIMILAR ROOM PROFILES":"CHECKING ROOM");
 else if(room>=0)snprintf(room_detail,sizeof(room_detail),"%s %u%%  AMP %d dB",verifying?"VERIFY":"MATCH",room_tracker.confidence,monitor_scene_db()/100);
 else snprintf(room_detail,sizeof(room_detail),"%s %u%%  AMP %d dB",room_tracker.ambiguous?"AMBIGUOUS":"NO MATCH",room_tracker.confidence,monitor_scene_db()/100);
 text(1,20,106,200,room_detail,NOVA_CAP);fill(20,126,200,1,NOVA_DIM);
 pill(10,211,28,27,"<",false);pill(45,211,65,27,running?"STOP":"START",running);pill(117,211,78,27,"LEARN",false);pill(202,211,28,27,">",false);
 if(!n){center(1,20,145,200,input_waiting?"WAITING FOR RF INPUT":running?"NO ACTIVITY IDENTIFIED":"START RF TO MONITOR",NOVA_CAP);center(1,20,166,200,running?"LEARN AN EVENT BELOW":"UNCLASSIFIED RF ACTIVITY",NOVA_CAP);return;}
 for(unsigned row=0;row<3&&row+list_scroll<n;row++){monitor_item *item=&items[row+list_scroll];int y=132+(int)row*26;fill(20,y+1,2,22,item->color);text(1,28,y,40,item->kind==MONITOR_EVENT?"EVENT":item->kind==MONITOR_CANDIDATE?"MAYBE":item->kind==MONITOR_UNCLASSIFIED?"RF":"LABEL",NOVA_CAP);text(1,70,y,99,item->name,NOVA_WHITE);char confidence[12],amplitude[20];if(item->kind==MONITOR_UNCLASSIFIED)snprintf(confidence,sizeof(confidence),"RAW");else snprintf(confidence,sizeof(confidence),"%u%%",item->confidence);snprintf(amplitude,sizeof(amplitude),"AMP %d dB",item->amplitude_db/100);text(1,176,y,44,confidence,item->color);text(1,70,y+13,100,amplitude,NOVA_CAP);}
}
static void draw_footer(void){
 if(view==2)return;
 const char *label=running?"BURSTS / STOP":frozen?"FROZEN / START":"START";
#ifdef PORTABLE_RF_NATIVE_CANVAS
 text(1,8,footer_y()-22,140,label,NOVA_CYAN);text(1,native_plot_page()?plot_screen_width()-57:183,footer_y()-22,51,running?"FREEZE":"EXIT",NOVA_CAP);
 if(pending_save||signature_pending||event_files.pending>=0)fill(150,footer_y()-15,4,4,0xff6a5f);
#else
 text(1,8,ui_height-22,140,label,NOVA_CYAN);text(1,183,ui_height-22,51,running?"FREEZE":"EXIT",NOVA_CAP);
 if(pending_save||signature_pending||event_files.pending>=0)fill(150,ui_height-15,4,4,0xff6a5f);
#endif
}
static void draw_start(void){
 center(0,20,46,200,"RF SPECTRUM",NOVA_CYAN);center(1,20,68,200,"NOVA-7",NOVA_CAP);if(capture_error)center(1,12,85,216,message,0xff6a5f);pill(68,108,104,38,"START",true);
 center(1,20,156,200,"LIVE RF RECEIVER",NOVA_CAP);center(1,20,174,200,"NOMINAL MHz / DIGITAL dBFS",NOVA_CAP);pill(77,202,86,28,"CONTROLS",false);text(1,16,12,40,"EXIT",NOVA_CAP);
}
#include "rf_controls.inc"
static void draw_popup(void){
 round_rect(20,44,200,155,18,NOVA_DIM);round_rect(21,45,198,153,17,0);center(1,30,54,180,"LABEL FREQUENCY",NOVA_CAP);char f[20];freq_text(editing.frequency_hz,f);center(0,28,76,184,f,NOVA_CYAN);
 round_rect(31,104,178,32,10,NOVA_DIM);round_rect(32,105,176,30,9,0);text(1,40,112,161,editing.name[0]?editing.name:"NAME THIS ACTIVITY",editing.name[0]?NOVA_WHITE:NOVA_CAP);
 for(unsigned i=0;i<8;i++){int x=32+(int)i*23;if(i==editing.color)round_rect(x-2,144,19,19,9,NOVA_WHITE);round_rect(x,146,15,15,7,label_colors[i]);}
 pill(28,173,59,26,"CANCEL",false);if(edit_slot>=0)pill(91,173,59,26,"DELETE",false);pill(edit_slot>=0?154:126,173,edit_slot>=0?59:87,26,"SAVE",true);
 center(1,10,207,220,"TAP NAME TO TYPE / 16 CHAR MAX",NOVA_CAP);
}
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
static void draw_keyboard(void){
 text(1,18,15,40,"<",NOVA_CYAN);text(1,45,15,176,"LABEL NAME",NOVA_CAP);fill(18,40,204,1,NOVA_DIM);
 text(1,18,46,204,editing.name,NOVA_CYAN);
 for(unsigned key=0;key<PWK_COUNT;key++){
  portable_watch_key_rect r;(void)portable_watch_key_bounds(key,&r);
  bool selected=key_choice==key;fill(r.x,r.y,r.w,r.h,selected?NOVA_DIM:NOVA_LINE);fill(r.x,r.y,r.w,1,selected?NOVA_CYAN:NOVA_DIM);
  unsigned ch=portable_watch_key_character(key_page,key);char label[2]={(char)(ch?ch:' '),0};
  const char *caption=key==PWK_PAGE?"ABC/#":key==PWK_DELETE?"DELETE":key==PWK_DONE?"DONE":ch==32?"_":label;
  text(1,r.x+5,r.y+(key<PWK_CHARACTERS?3:5),r.w-10,caption,NOVA_CYAN);
 }
 char status[40];snprintf(status,sizeof(status),"%u / 16 CHARACTERS",(unsigned)strlen(editing.name));text(1,18,211,204,toast_message?toast_message:status,NOVA_CAP);
}
#endif
#ifdef PORTABLE_RF_NATIVE_CANVAS
static int toast_top(void){if(page==PAGE_MAIN&&view<2&&started)return footer_y()-42;return page==PAGE_EVENT_LABEL?177:page==PAGE_EVENTS?28:page==PAGE_EVENT_CAPTURE?58:page==PAGE_EVENT_EXAMPLES?32:198;}
#else
static int toast_top(void){if(page==PAGE_MAIN&&view<2&&started)return ui_height-42;return page==PAGE_EVENT_LABEL?177:page==PAGE_EVENTS?28:page==PAGE_EVENT_CAPTURE?58:page==PAGE_EVENT_EXAMPLES?32:198;}
#endif
#ifdef PORTABLE_RF_SHARED_CANVAS
extern bool portable_sdr_lifecycle_start(void);
extern uint32_t portable_sdr_canvas_geometry_revision(void);
#ifdef PORTABLE_NATIVE_CUSTODY_FENCE
#include "PortableNativeCustody.h"
#endif
extern bool portable_sdr_canvas_refresh_geometry(void);
/* Geometry is reported by the logical capability. Resize only bounded view
 * state; saved records, DSP state and the 228-burst history remain owned here. */
static int rf_view_width,rf_view_height;
static uint32_t rf_view_revision;
static bool rf_refresh_logical_geometry(void){
 if(!portable_sdr_canvas_refresh_geometry())return false;
 uint32_t revision=portable_sdr_canvas_geometry_revision();
 int width=app->screen_width(),height=app->screen_height();
 if(!revision)return false;
 if(revision==rf_view_revision&&width==rf_view_width&&height==rf_view_height)return true;
 bool resized=width!=rf_view_width||height!=rf_view_height;
 if(width<160||width>1024||height<160||height>1024)return false;
 int old_width=PLOT_W,old_rows=HISTORY_H;
 int new_width=width-12,new_height=height-74-RF_NATIVE_STATUS_HEIGHT;
 int new_rows=new_height<RF_PLOT_MAX_H?new_height:RF_PLOT_MAX_H;
 if(new_width<1||new_width>RF_PLOT_MAX_W||new_height<1||new_height>RF_PLOT_MAX_SIDE)return false;
 if(rf_bulk&&rf_view_width&&resized){
  uint8_t row[RF_PLOT_MAX_H];
  if(old_rows!=new_rows)for(unsigned column=0;column<RF_HISTORY_COLUMNS;column++){
   memcpy(row,history[column],(size_t)old_rows);
   for(int y=0;y<new_rows;y++)history[column][y]=row[new_rows>1?y*(old_rows-1)/(new_rows-1):0];
  }
  uint16_t peaks[RF_PLOT_MAX_W];memcpy(peaks,peak_levels,(size_t)old_width*sizeof(*peaks));
  for(int x=0;x<new_width;x++)peak_levels[x]=peaks[new_width>1?x*(old_width-1)/(new_width-1):0];
 }
 rf_view_width=width;rf_view_height=height;rf_view_revision=revision;
 rf_plot_width=new_width;rf_plot_height=new_height;
 ui_height=(height*240+width-1)/width;if(ui_height<240)ui_height=240;
 if(rf_bulk&&spectrum.transforms&&resized){
  const uint32_t *values=cfa_background()?filtered_amplitude:spectrum.amplitude_q24;
  rf_dsp_resample_values(&spectrum,values,spec_levels,spec_db,PLOT_W);
  rf_dsp_resample_values(&spectrum,values,fall_levels,fall_db,PLOT_H);
 }
 contact_down=contact_plot=contact_drag=contact_moved=contact_controls=false;
 paper_contact=(springboard_contact){0};
 controls_move(controls_scroll);
 dirty=urgent_draw=true;utility_frame_reset();return true;
}
#endif

static void draw(void){
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 if(text_active||text_client.retained)return;
#endif
 if(!utility_frame_begin(app))return;
if(paper&&paper->begin)paper->begin();else {
#ifdef PORTABLE_NOVA_UI
 portable_nova_begin();
#else
 app->clear();
#endif
 }
 if(page==PAGE_RECEIVER)draw_receiver();else if(page>=PAGE_SHARED)draw_shared();else if(page==PAGE_EVENTS)draw_events();else if(page==PAGE_EVENT_LABEL)draw_event_label();else if(page==PAGE_EVENT_CAPTURE)draw_event_capture();else if(page==PAGE_EVENT_EXAMPLES)draw_event_examples();else if(page==PAGE_SIGNATURES)draw_signatures();else if(page==PAGE_SIGNATURE_EDIT)draw_signature_edit();else if(page==PAGE_CONTROLS)draw_controls();else if(page==PAGE_LABEL)draw_popup();
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
 else if(page==PAGE_KEYBOARD)draw_keyboard();
#endif
 else if(!started)draw_start();else{draw_tabs();if(view==2)draw_monitor();else draw_plot();draw_footer();if(capture_error||input_waiting){round_rect(25,166,190,29,10,NOVA_DIM);round_rect(26,167,188,27,9,0);center(1,30,172,180,message,0xff6a5f);}}
 if(toast_message&&page!=PAGE_KEYBOARD){int y=toast_top();round_rect(14,y,212,28,14,NOVA_DIM);round_rect(15,y+1,210,26,13,0);text(1,23,y+5,undo_slot>=0?145:194,toast_message,NOVA_TEXT);if(undo_slot>=0)text(1,174,y+5,45,"UNDO",NOVA_CYAN);}
 app->present(false);painted=app->millis();dirty=false;
}

#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
static char keyboard_before[17];
#endif
static void set_page(unsigned next){if(next==PAGE_CONTROLS&&page!=PAGE_CONTROLS)controls_scroll=0;page=next;urgent_draw=true;contact_down=contact_plot=contact_controls=false;if(app->struct_size>=offsetof(t5_app_api_v1,set_back_exits_app)+sizeof(app->set_back_exits_app)&&app->set_back_exits_app)app->set_back_exits_app(false);dirty=true;}
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
static void keyboard_begin(void){
 memcpy(keyboard_before,editing.name,sizeof(keyboard_before));key_page=PWK_INITIAL_PAGE;key_choice=0;toast_message=NULL;set_page(PAGE_KEYBOARD);
}
static void keyboard_cancel(void){if(shared_keyboard){shared_keyboard=false;set_page(PAGE_SHARED_EDIT);return;}memcpy(editing.name,keyboard_before,sizeof(editing.name));key_choice=0;set_page(event_keyboard?PAGE_EVENT_LABEL:signature_keyboard?PAGE_SIGNATURE_EDIT:PAGE_LABEL);}
static void keyboard_activate(unsigned key){
 if(page!=PAGE_KEYBOARD || key>=PWK_COUNT)return;
 size_t n=strlen(editing.name);
 if(key<PWK_CHARACTERS){unsigned ch=portable_watch_key_character(key_page,key);if(ch && n<RF_LABEL_NAME_MAX){editing.name[n]=(char)ch;editing.name[n+1]=0;}}
 else if(key==PWK_PAGE)key_page=(key_page+1)%PWK_PAGES;
 else if(key==PWK_DELETE){if(n)editing.name[n-1]=0;}
 else if(key==PWK_DONE){if(shared_keyboard){shared_keyboard_done();return;}key_choice=0;set_page(event_keyboard?PAGE_EVENT_LABEL:signature_keyboard?PAGE_SIGNATURE_EDIT:PAGE_LABEL);}
 dirty=true;
}
#else
/* Only the copied name is edited. Done returns to the existing app editor;
 * its Save/Train actions retain sole authority to change saved records. */
static void keyboard_begin(void){
 if(text_active||text_client.retained)return;
 text_return_page=page;shared_keyboard=page==PAGE_SHARED_EDIT;
 text_state=(risc_text_entry_state_v1){.struct_size=sizeof(text_state)};
 text_closing=text_home=false;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 text_checkpoint=(portable_text_checkpoint_client){0};text_policy_continuity=false;
#endif
 const char *caption=shared_keyboard?"SIGNAL NAME":page==PAGE_EVENT_LABEL?"EVENT NAME":page==PAGE_SIGNATURE_EDIT?"SIGNATURE NAME":"LABEL NAME";
 int rc=portable_text_client_begin(&text_client,runtime,caption,editing.name,sizeof(editing.name));
 if(rc!=RISC_TEXT_ENTRY_OK){shared_keyboard=false;if(!text_client.retained)notify("TEXT INPUT UNAVAILABLE / RETRY");return;}
 text_active=true;toast_message=NULL;set_page(PAGE_KEYBOARD);
#ifdef PORTABLE_TEXT_INPUT_POLICY
 rc=portable_text_checkpoint_enable(&text_client,&text_checkpoint);
 if(rc!=RISC_TEXT_ENTRY_OK&&!text_client.retained){text_closing=true;text_state.state=RISC_TEXT_ENTRY_CANCELLED;notify("TEXT INPUT UNAVAILABLE / RETRY");}
#endif
}
#ifdef PORTABLE_TEXT_INPUT_POLICY
static void text_policy(void){
 if(!text_checkpoint.pausing&&!text_checkpoint.paused){
  risc_text_entry_checkpoint_state_v1 snapshot={.struct_size=sizeof(snapshot)};
  int rc=portable_text_checkpoint_snapshot(&text_client,&text_checkpoint,&snapshot);
  if(rc!=RISC_TEXT_ENTRY_OK||text_client.retained)return;
  rc=portable_text_adapter_policy_prepare(snapshot.flags,&text_policy_continuity);
  if(rc<0){(void)portable_text_client_retain(&text_client);return;}
  if(!rc)return;
 }
 int rc=portable_text_checkpoint_pause_mode(&text_client,&text_checkpoint,text_policy_continuity);
 if(rc!=RISC_TEXT_ENTRY_OK||text_client.retained)return;
 uint32_t flags=0;int policy=portable_text_adapter_policy_apply(text_policy_continuity,&flags);
 if(policy<0){(void)portable_text_client_retain(&text_client);return;}
 if(text_client.retained)return;
 if(policy>0){text_state.state=RISC_TEXT_ENTRY_CANCELLED;text_closing=true;return;}
 (void)portable_text_checkpoint_resume(&text_client,&text_checkpoint,flags);
}
#endif
static void text_step(void){
 if(!text_active||text_client.retained)return;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 if(portable_text_adapter_policy_capture()<0){(void)portable_text_client_retain(&text_client);return;}
 if(!text_closing&&(text_checkpoint.pausing||text_checkpoint.paused)){
  int attention=portable_text_adapter_attention();
  if(attention<0){(void)portable_text_client_retain(&text_client);return;}
  if(!attention){text_policy();return;}
  text_state.state=RISC_TEXT_ENTRY_CANCELLED;text_closing=true;
 }
#endif
 if(!text_closing){
  int rc=portable_text_client_poll(&text_client,&text_state);
#ifdef PORTABLE_TEXT_INPUT_POLICY
  if(text_client.retained)return;
  if(portable_text_adapter_policy_capture()<0){(void)portable_text_client_retain(&text_client);return;}
#endif
  if(rc==RISC_TEXT_ENTRY_AGAIN||rc==RISC_TEXT_ENTRY_RETAINED||text_client.retained)return;
  if(rc!=RISC_TEXT_ENTRY_OK){text_state.state=RISC_TEXT_ENTRY_CANCELLED;notify("TEXT INPUT UNAVAILABLE / RETRY");}
  else if(text_state.state==RISC_TEXT_ENTRY_EDITING){
#ifdef PORTABLE_TEXT_INPUT_POLICY
   text_policy();
#endif
   return;
  }
  text_closing=true;
 }
 int rc=portable_text_client_close(&text_client);
 if(rc!=RISC_TEXT_ENTRY_OK||text_client.retained)return;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 text_checkpoint=(portable_text_checkpoint_client){0};
#endif
 text_active=text_closing=false;text_home=(text_state.flags&RISC_TEXT_ENTRY_HOME_CANCEL)!=0;
 if(text_state.state==RISC_TEXT_ENTRY_ACCEPTED){
  memset(editing.name,0,sizeof(editing.name));
  memcpy(editing.name,text_state.text,strlen(text_state.text));
  if(shared_keyboard)shared_keyboard_done();else set_page(text_return_page);
 }else{shared_keyboard=false;set_page(text_return_page);}
 memset(&text_state,0,sizeof(text_state));
}
#endif
static void save_label(void){
 unsigned start=0,end=(unsigned)strlen(editing.name);while(start<end&&editing.name[start]==' ')start++;while(end>start&&editing.name[end-1]==' ')end--;if(start)for(unsigned i=0;i<end-start;i++)editing.name[i]=editing.name[start+i];editing.name[end-start]=0;
 if(!rf_label_valid(&editing)){notify("ENTER A LABEL NAME");return;}
 int slot=edit_slot;if(slot<0)for(unsigned i=0;i<RF_LABEL_MAX;i++)if(!labels[i].present && !(load_errors&(2u<<i))){slot=(int)i;break;}if(slot<0){notify(load_errors?"RETRY STORAGE FIRST":"8 LABEL LIMIT / DELETE ONE");return;}
 if(load_errors&(2u<<(unsigned)slot)){notify("RETRY STORAGE FIRST");return;}
 labels[slot]=editing;label_active[slot]=level_valid[slot]=false;pending_save|=(uint16_t)(2u<<slot);persist();set_page(PAGE_MAIN);
}
static void delete_label(int slot){
 if(slot<0||slot>=(int)RF_LABEL_MAX||!labels[slot].present)return;
 if(load_errors&(2u<<(unsigned)slot)){notify("RETRY STORAGE FIRST");return;}
 deleted=labels[slot];undo_slot=slot;labels[slot]=(rf_label){0};label_active[slot]=level_valid[slot]=false;pending_save|=(uint16_t)(2u<<slot);persist();set_page(PAGE_MAIN);notify(pending_save?"DELETE NOT SAVED":"LABEL DELETED");
}
static void undo_delete(void){
 if(undo_slot<0)return;
 int slot=undo_slot;if(labels[slot].present){slot=-1;for(unsigned i=0;i<RF_LABEL_MAX;i++)if(!labels[i].present && !(load_errors&(2u<<i))){slot=(int)i;break;}}
 if(slot<0){notify("8 LABEL LIMIT / CANNOT UNDO");return;}labels[slot]=deleted;pending_save|=(uint16_t)(2u<<slot);undo_slot=-1;toast_message=NULL;persist();dirty=true;
}
static void open_label(int slot,uint32_t frequency){
 signature_keyboard=false;event_keyboard=false;
 if(slot<0){unsigned tolerance=2*sample_rate/RF_SIGNATURE_FFT;for(unsigned i=0;i<RF_LABEL_MAX;i++)if(labels[i].present){unsigned t=labels[i].tolerance_hz;if(t<tolerance)t=tolerance;uint32_t difference=labels[i].frequency_hz>frequency?labels[i].frequency_hz-frequency:frequency-labels[i].frequency_hz;if(difference<=t){slot=(int)i;break;}}}
 edit_slot=slot;
 if(slot>=0)editing=labels[slot];else{if(saved_count()==RF_LABEL_MAX){notify("8 LABEL LIMIT / DELETE ONE");return;}editing=(rf_label){.present=true,.frequency_hz=frequency,.tolerance_bins=2};for(unsigned c=0;c<8;c++){bool used=false;for(unsigned i=0;i<RF_LABEL_MAX;i++)if(labels[i].present&&labels[i].color==c)used=true;if(!used){editing.color=(uint8_t)c;break;}}}
 toast_message=NULL;set_page(PAGE_LABEL);
}
static void settings_change(unsigned setting,int direction,int segment){
 storage_discard_confirm=false;
 if(setting==13){shared_open(2);return;}
 if(setting==12){shared_open(1);return;}
 if(setting==0)return; /* Reserved legacy source setting is no longer exposed. */
 if(setting!=11 && (load_errors&1u)){notify("RETRY STORAGE FIRST");return;}

 switch(setting){
 case 1:case 2:{uint32_t min=rf_identity_low_hz(&prefs.identity),max=rf_identity_high_hz(&prefs.identity),step=prefs.identity.sample_rate_hz/32u;uint32_t current=setting==1?prefs.low_hz:prefs.high_hz;int64_t v=(int64_t)current+direction*(int64_t)step;if(v<min)v=min;if(v>max)v=max;if((setting==1&&v>=prefs.high_hz)||(setting==2&&v<=prefs.low_hz))return;if(setting==1)prefs.low_hz=(uint32_t)v;else prefs.high_hz=(uint32_t)v;break;}
 case 3:prefs.log_frequency=segment==0;break;case 4:prefs.log_amplitude=segment==0;break;case 5:prefs.show_labels=segment==0;break;case 6:prefs.palette=(uint8_t)clamp_int((int)prefs.palette+direction,0,4);build_palette();break;case 7:prefs.gain_db=(int8_t)clamp_int(prefs.gain_db+direction*3,-24,60);break;case 8:prefs.window=(uint8_t)clamp_int((int)prefs.window+direction,0,4);break;case 9:if(receiver_extended&&direction>0&&prefs.fft_size*2u>receiver_caps.max_pairs){notify("RECEIVER COHERENT BURST LIMIT");return;}if(!receiver_extended&&direction>0){notify("LEGACY MAX 256 / RECEIVER");return;}prefs.fft_size=(uint16_t)clamp_int(direction>0?prefs.fft_size*2:prefs.fft_size/2,256,8192);break;case 10:prefs.threshold_db=(int8_t)clamp_int(prefs.threshold_db+direction*5,-90,-20);break;case 11:{bool resume=capture_requested;pause_capture();capture_requested=false;if(event_files.pending>=0||event_files.ready!=3)event_retry();if(temporal_retained())return;signature_load();signature_save();if(load_errors){reload_storage();configure_dsp();build_palette();}persist();capture_requested=resume;portable_rf_capture_resume();notify(store_message?store_message:(event_files.pending>=0||event_files.ready!=3)?(event_message?event_message:"APP DATA UNAVAILABLE"):"SAVED DATA LOADED");dirty=true;return;}default:return;
 }
 configure_dsp();pending_save|=1;persist();dirty=true;
}
static void discard_pending_storage(void){
 if(!pending_save)return;
 if(!storage_discard_confirm){storage_discard_confirm=true;notify("DISCARD UNSAVED EDITS?");return;}
 stop();load_errors|=pending_save;pending_save=0;storage_discard_confirm=false;
 reload_storage();configure_dsp();build_palette();
 notify(load_errors?"SAVED DATA UNREAD / RETRY":"SAVED RECORDS RELOADED");
}
/* Paper presentation owns source-aware touch sampling. Its adapter deliberately
 * does not also publish T5 touch taps. Consume that one source exactly once and
 * let this controller own every hit target, including its top-left chrome. */
static void normalize_input(t5_app_input_t *input){
 paper_contact=(springboard_contact){0};
 if(!paper||!paper->contact)return;
 paper->contact(&paper_contact);
 bool release=paper_contact.valid&&paper_contact.released&&!paper_contact.cancelled&&paper_contact.tap_eligible;
 input->tapped=release;
 if(release){input->touch_x=paper_contact.x;input->touch_y=paper_contact.y;}
 if(release&&paper_contact.x<44&&paper_contact.y<40&&input->exit_requested&&(input->buttons&T5_APP_BUTTON_BACK)){
  input->exit_requested=false;input->buttons&=~T5_APP_BUTTON_BACK;
 }
}
static bool process_contact(void){
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 if(text_active||text_client.retained)return false;
#endif
 char caption[40];cursor_layout(caption);
 t5_app_contact_t contact={0};
 if(paper&&paper->contact){
  if(paper_contact.cancelled){contact_down=contact_plot=contact_controls=contact_drag=contact_moved=false;return true;}
  if(!paper_contact.valid)return false;
  contact=(t5_app_contact_t){paper_contact.down,paper_contact.x,paper_contact.y};
  if(contact.down&&!contact_down&&!paper_contact.tap_eligible)return false;
 }else{if(!optional_contact()||!app->touch_contact(&contact))return false;}
 int x=ui_unx(contact.x),y=ui_uny(contact.y);
 bool consumed=false;
 if(contact.down){
  if(!contact_down){contact_down=true;contact_controls=page==PAGE_CONTROLS&&hit(x,y,0,CONTROLS_TOP,240,CONTROLS_BOTTOM-CONTROLS_TOP);controls_touch_y=y;controls_touch_scroll=controls_scroll;contact_plot=page==PAGE_MAIN&&started&&view<2&&hit(x,y,PLOT_X,PLOT_Y,PLOT_W,PLOT_H)&&!(cursor_visible&&hit(x,y,pill_x,pill_y,pill_w,pill_h));contact_moved=false;
   if(contact_plot){int coordinate=view==1?y-PLOT_Y:x-PLOT_X;drag_origin=coordinate;int cursor=(int)rf_dsp_column_at(&dsp_config,cursor_hz,view==1?PLOT_H:PLOT_W);contact_drag=!cursor_visible||abs_int(cursor-coordinate)<=14;if(contact_drag){cursor_hz=rf_dsp_frequency_at(&dsp_config,(unsigned)coordinate,view==1?PLOT_H:PLOT_W);cursor_visible=true;dirty=true;}}
  }else if(contact_controls){if(abs_int(y-controls_touch_y)>6)contact_moved=true;if(contact_moved){controls_move(controls_touch_scroll+controls_touch_y-y);consumed=true;}}
  else if(contact_plot){int coordinate=clamp_int(view==1?y-PLOT_Y:x-PLOT_X,0,view==1?PLOT_H-1:PLOT_W-1);if(abs_int(coordinate-drag_origin)>6){contact_moved=true;contact_drag=true;}if(contact_drag){cursor_hz=rf_dsp_frequency_at(&dsp_config,(unsigned)coordinate,view==1?PLOT_H:PLOT_W);cursor_visible=true;dirty=true;}}
 }else if(contact_down){consumed=contact_plot||(contact_controls&&contact_moved);if(contact_plot&&!contact_drag&&!contact_moved){cursor_visible=false;dirty=true;}contact_down=contact_plot=contact_controls=false;}
 return consumed;
}
/* Shared Home/QuickActions calls this before queuing a different app. A normal
 * edit veto is not a failed radio cleanup and must keep this UI interactive. */
bool portable_app_before_launch(const char *destination){
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 if(text_active||text_client.active||text_client.acquired||text_client.suspended||text_client.retained)return false;
#endif
 if(cfa_learning_kind){notify("SAVE OR CANCEL LEARNING");set_page(PAGE_SHARED_CAPTURE);return false;}
 (void)destination;
 if(!rf_bulk||!portable_radio_services_safe())return false;
 stop();if(!signature_exit_ready()||!temporal_exit_ready())return false;
 persist();if(pending_save){set_page(PAGE_CONTROLS);controls_scroll=CONTROLS_MAX_SCROLL;notify("RETRY STORAGE OR DISCARD");return false;}
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 bool draft=false;
#else
 bool draft=page==PAGE_KEYBOARD&&strcmp(editing.name,keyboard_before);
#endif
 if(page==PAGE_EVENT_LABEL||(page==PAGE_KEYBOARD&&event_keyboard)){
  const rt_label *saved=event_edit_slot>=0?&event_library.labels[event_edit_slot]:NULL;
  draft|=saved&&saved->present?(strcmp(editing.name,saved->name)||event_edit_shift!=saved->shift_limit):editing.name[0]!=0;
 }else if(page==PAGE_SIGNATURE_EDIT||(page==PAGE_KEYBOARD&&signature_keyboard)){
  const rf_signature *saved=signature_slot>=0?&signatures[signature_slot]:NULL;
  draft|=saved&&saved->kind?(strcmp(editing.name,saved->name)||editing.color!=saved->kind):editing.name[0]!=0;
 }else if(page==PAGE_LABEL||page==PAGE_KEYBOARD){
  const rf_label *saved=edit_slot>=0?&labels[edit_slot]:NULL;
  draft|=saved&&saved->present?(strcmp(editing.name,saved->name)||editing.color!=saved->color||editing.frequency_hz!=saved->frequency_hz||editing.tolerance_hz!=saved->tolerance_hz||editing.tolerance_bins!=saved->tolerance_bins):editing.name[0]!=0;
 }
 if(draft){notify("SAVE OR CANCEL EDIT FIRST");return false;}
 return true;
}
static bool request_root_exit(void){if(cfa_learning_kind){notify("SAVE OR CANCEL LEARNING");set_page(PAGE_SHARED_CAPTURE);return false;}
 if(!portable_app_before_launch(NULL))return false;
#ifdef RF_RETURN_APP
 if(!runtime->request_launch||!runtime->request_launch(RF_RETURN_APP)){message="EXIT FAILED / RETRY";notify(message);return false;}
#endif
 return true;
}
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
static bool request_text_home(void){
 /* Physical/header Home keeps its deployed destination, distinct from the
  * app's nested Back/root-return route on the resident paper profile. */
#ifdef PORTABLE_HOME_APP
 const char *destination=PORTABLE_HOME_APP;
#elif defined(RF_RETURN_APP)
 const char *destination=RF_RETURN_APP;
#else
 const char *destination=NULL;
#endif
 if(!portable_app_before_home())return false;
 bool needs_launch=destination!=NULL;
#ifdef PORTABLE_RESIDENT_SHELL_CLIENT
 /* The resident adapter resumes the existing Home host when this child ends. */
 if(destination&&!strcmp(destination,"default.elf"))needs_launch=false;
#endif
 if(needs_launch&&(!runtime->request_launch||!runtime->request_launch(destination))){home_exit_requested=false;message="EXIT FAILED / RETRY";notify(message);return false;}
 return true;
}
#endif
static bool tap_action(int x,int y,bool *toggle_requested,bool *freeze_requested){
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 /* One coalesced touch/navigation event cannot activate a second action after
  * crown input transfers ownership to the shared host. */
 if(text_active||text_client.retained)return false;
#endif
 char caption[40];cursor_layout(caption);
#ifdef PORTABLE_RF_NATIVE_CANVAS
 if(x<0||y<0||x>=(native_plot_page()?plot_screen_width():240)||y>=(native_plot_page()?plot_screen_height():rf_native_canvas?native_page_height():ui_stretched()?240:ui_height))return false;
#else
 if(x<0||y<0||x>=240||y>=(ui_stretched()?240:ui_height))return false;
#endif
 if(page==PAGE_RECEIVER){receiver_tap(x,y);return false;}
 if(page!=PAGE_KEYBOARD&&toast_message&&hit(x,y,14,toast_top(),212,28)){if(undo_slot>=0&&x>=167)undo_delete();else{toast_message=NULL;dirty=true;}return false;}
 if(page>=PAGE_SHARED){shared_tap(x,y);return false;}
 if(page==PAGE_EVENTS||page==PAGE_EVENT_LABEL||page==PAGE_EVENT_CAPTURE||page==PAGE_EVENT_EXAMPLES){event_tap(x,y,toggle_requested);return false;}
 if(page==PAGE_SIGNATURES||page==PAGE_SIGNATURE_EDIT){signature_tap(x,y,toggle_requested);return false;}
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
 if(page==PAGE_KEYBOARD){if(hit(x,y,8,4,48,36)){keyboard_cancel();return false;}int key=portable_watch_key_hit(x,y);if(key>=0){key_choice=(unsigned)key;keyboard_activate((unsigned)key);}return false;}
#endif
 if(page==PAGE_LABEL){if(hit(x,y,31,104,178,32)){keyboard_begin();}else if(y>=140&&y<166&&x>=28&&x<216){editing.color=(uint8_t)clamp_int((x-28)/23,0,7);dirty=true;}else if(y>=169&&y<203){if(x>=24&&x<89)set_page(PAGE_MAIN);else if(edit_slot>=0&&x>=89&&x<152)delete_label(edit_slot);else if(x>=(edit_slot>=0?152:122)&&x<218)save_label();}return false;}
 if(page==PAGE_CONTROLS){if(y>=21&&y<45){receiver_scroll=0;set_page(PAGE_RECEIVER);return false;}if(hit(x,y,79,ui_height-39,82,32)){set_page(PAGE_MAIN);return false;}if(y<CONTROLS_TOP||y>=CONTROLS_BOTTOM)return false;unsigned position=(unsigned)(y-CONTROLS_TOP+controls_scroll),setting=position/CONTROLS_ROW_HEIGHT+1;int row_y=(int)(position%CONTROLS_ROW_HEIGHT);if(setting>CONTROLS_COUNT||row_y<4||row_y>=44)return false;if(controls_segment(setting)){if(x>=110&&x<165)settings_change(setting,0,0);else if(x>=171&&x<232)settings_change(setting,0,1);}else if(setting==11||setting==12||setting==13){if(setting==11&&pending_save&&x>=171&&x<232)discard_pending_storage();else if(x>=110&&x<232)settings_change(setting,0,0);}else if(x>=90&&x<122)settings_change(setting,-1,0);else if(x>=200&&x<232)settings_change(setting,1,0);return false;}
 if(!started){if(hit(x,y,68,102,104,48))*toggle_requested=true;else if(hit(x,y,72,196,98,38)){list_scroll=0;set_page(PAGE_CONTROLS);}else if(hit(x,y,6,4,50,34))return request_root_exit();return false;}
#ifdef PORTABLE_RF_NATIVE_CANVAS
 if(y>=8&&y<42){if(x>=header_x(4)&&x<header_x(55)){view=0;list_scroll=0;lab_edit=false;}else if(x>=header_x(58)&&x<header_x(108)){view=1;list_scroll=0;lab_edit=false;}else if(x>=header_x(111)&&x<header_x(185)){view=2;list_scroll=0;lab_edit=false;}else if(x>=header_x(188)&&x<header_x(210)&&view!=2){if(load_errors&1u)notify("RETRY STORAGE FIRST");else{prefs.show_labels=!prefs.show_labels;pending_save|=1;persist();}}else if(x>=header_x(213)&&x<header_x(240)){list_scroll=0;set_page(PAGE_CONTROLS);}if(page==PAGE_MAIN)set_page(PAGE_MAIN);dirty=true;return false;}
#else
 if(y>=8&&y<42){if(x>=4&&x<55){view=0;list_scroll=0;lab_edit=false;}else if(x>=58&&x<108){view=1;list_scroll=0;lab_edit=false;}else if(x>=111&&x<185){view=2;list_scroll=0;lab_edit=false;}else if(x>=188&&x<210&&view!=2){if(load_errors&1u)notify("RETRY STORAGE FIRST");else{prefs.show_labels=!prefs.show_labels;pending_save|=1;persist();}}else if(x>=213&&x<240){list_scroll=0;set_page(PAGE_CONTROLS);}if(page==PAGE_MAIN)set_page(PAGE_MAIN);dirty=true;return false;}
#endif
 if(view==2){if(hit(x,y,161,44,64,37)){lab_edit=!lab_edit;list_scroll=0;set_page(PAGE_MAIN);return false;}if(lab_edit){unsigned order[8],n=ordered_labels(order);if(y>=88&&y<198){unsigned row=(unsigned)(y-88)/55+list_scroll;if(row<n){if(x>=182&&x<220)delete_label((int)order[row]);else if(x>=20&&x<181)open_label((int)order[row],0);}}if(y>=200&&y<235){if(x>=16&&x<68&&list_scroll)list_scroll--;else if(x>=173&&x<224&&list_scroll+2<n)list_scroll++;}}else if(y>=210){monitor_item items[17];unsigned n=monitor_items(items);if(x<39&&list_scroll)list_scroll--;else if(x>=45&&x<111)*toggle_requested=true;else if(x>=117&&x<196){shared_open(2);}else if(x>=202&&list_scroll+3<n)list_scroll++;}else if(hit(x,y,20,85,200,41)){shared_open(1);}dirty=true;return false;}
 if(cursor_visible&&hit(x,y,pill_x,pill_y,pill_w,pill_h)){open_label(-1,cursor_hz);return false;}
 if(hit(x,y,PLOT_X,PLOT_Y,PLOT_W,PLOT_H)){int coordinate=view==1?y-PLOT_Y:x-PLOT_X;int current=(int)rf_dsp_column_at(&dsp_config,cursor_hz,view==1?PLOT_H:PLOT_W);if(cursor_visible&&abs_int(current-coordinate)>14)cursor_visible=false;else{cursor_visible=true;cursor_hz=rf_dsp_frequency_at(&dsp_config,(unsigned)coordinate,view==1?PLOT_H:PLOT_W);}dirty=true;return false;}
#ifdef PORTABLE_RF_NATIVE_CANVAS
 if(y>=footer_y()-24&&y<footer_y()){if(x>=6&&x<(native_plot_page()?plot_screen_width()-90:150))*toggle_requested=true;else if(x>=(native_plot_page()?plot_screen_width()-86:154)&&x<(native_plot_page()?plot_screen_width():240)){if(running)*freeze_requested=true;else return request_root_exit();}}return false;
#else
 if(y>=ui_height-24&&y<ui_height){if(x>=6&&x<150)*toggle_requested=true;else if(x>=154&&x<240){if(running)*freeze_requested=true;else return request_root_exit();}}return false;
#endif
}
static bool rf_bulk_create(void){
 rf_bulk_allocated=app->struct_size>=offsetof(t5_app_api_v1,psram_free)+sizeof(app->psram_free)&&app->psram_alloc&&app->psram_free;
 rf_bulk=rf_bulk_allocated?app->psram_alloc(sizeof(*rf_bulk)):&rf_resident_bulk;if(!rf_bulk)return false;memset(rf_bulk,0,sizeof(*rf_bulk));return true;
}
#include "context_signal_library.inc"

#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
/* Home is an explicit cancellation, distinct from local Back and an ordinary
 * app launch. Do not save pending edits as an incidental consequence of exit. */
bool portable_app_before_home(void){
 if(text_active||text_client.active||text_client.acquired||text_client.suspended||text_client.retained)return false;
 if(!rf_bulk||!portable_radio_services_safe()||event_data_scope.retained)return false;
 capture_requested=false;
 if(!portable_rf_suspend())return false;
 signature_goal=0;signature_capture_slot=-1;memset(&signature_capture,0,sizeof(signature_capture));
 event_armed=false;rt_segment_reset(&event_training);
 cfa_learning_kind=cfa_learning_samples=0;cfa_learning_saved=false;
 shared_keyboard=false;shared_name[0]=0;editing=(rf_label){0};
 /* These are local retry/checkpoint intentions, not live storage operations.
  * Saved bytes stay authoritative, including a prior uncertain commit that
  * completed with clean custody. Never rewrite them as part of Home exit. */
 pending_save=0;signature_pending=0;event_files.pending=-1;
 cfa_changed=false;event_neural_checkpoint=false;
 home_exit_requested=home_refusal_pending=true;set_page(PAGE_MAIN);return true;
}
#endif

/* Startup diagnostics contain stage names and timings only, never saved labels,
 * model bytes, or sampled RF data. Mark each potentially blocking storage or
 * service call without yielding or changing the startup service order. */
static uint32_t rf_startup_begin(const char *stage){
 uint32_t began=app->millis();
 if(runtime->diagnostic){char line[112];snprintf(line,sizeof(line),"SDR startup stage=%s phase=begin",stage);waterfall_log(line);}
 return began;
}
static void rf_startup_end(const char *stage,uint32_t began){
 if(runtime->diagnostic){char line[112];snprintf(line,sizeof(line),"SDR startup stage=%s phase=end elapsed_ms=%lu",stage,(unsigned long)(app->millis()-began));waterfall_log(line);}
}
#define RF_STARTUP_STEP(stage, operation) do { uint32_t began=rf_startup_begin(stage);operation;rf_startup_end(stage,began); } while(0)

void app_main(void){
#ifdef PORTABLE_RF_SHARED_CANVAS
 if(!portable_sdr_lifecycle_start())return;
 rf_view_width=rf_view_height=0;rf_view_revision=0;
#endif
 utility_frame_reset();
 app=t5_app_get_api(1);runtime=risc_runtime_get_api(1);waterfall_api=app;waterfall_runtime=runtime;
 if(!app||app->abi_version!=1||app->struct_size<offsetof(t5_app_api_v1,millis)+sizeof(app->millis)||!app->poll||!app->millis||!app->screen_width||!app->screen_height||!app->clear||!app->fill_rect||!app->present||!runtime||runtime->api_version!=1||runtime->struct_size<RISC_RUNTIME_CAPABILITIES_V1_SIZE||!runtime->acquire||!runtime->release||!runtime->yield_ms)return;
#ifdef PORTABLE_RF_NATIVE_CANVAS
 #if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 if(app->screen_width()<160||app->screen_width()>1024||app->screen_height()<160||app->screen_height()>1024)return;
#else
 if(app->screen_width()<240||app->screen_width()>1024||app->screen_height()<240||app->screen_height()>1024)return;
#endif
 paper=paper_presentation_get();if(paper&&app->screen_width()<240)return;ui_height=paper?app->screen_height()/(app->screen_width()/240):240;if(ui_height<240||ui_height>512)return;
 rf_native_canvas=false;
#if defined(PORTABLE_RF_NATIVE_CANVAS)&&defined(PORTABLE_NOVA_UI)
 rf_native_canvas=!paper;
 if(rf_native_canvas){ui_height=(app->screen_height()*240+app->screen_width()-1)/app->screen_width();if(ui_height<240)ui_height=240;}
#endif
 rf_plot_width=rf_native_canvas?app->screen_width()-12:228;
 rf_plot_height=rf_native_canvas?app->screen_height()-74-RF_NATIVE_STATUS_HEIGHT:ui_height-74;
 if(PLOT_W<1||PLOT_H<1||PLOT_W>RF_PLOT_MAX_W||PLOT_H>RF_PLOT_MAX_SIDE)return;
#else
 if(app->screen_width()<240||app->screen_width()>1024||app->screen_height()<240||app->screen_height()>1024)return;
 paper=paper_presentation_get();ui_height=paper?app->screen_height()/(app->screen_width()/240):240;if(ui_height<240||ui_height>512)return;
#endif
 if(!rf_bulk_create()){waterfall_log("SDR bulk memory unavailable");return;}
 waterfall_radio=NULL;preferences=NULL;storage=NULL;waterfall_grant=(risc_runtime_capability_v1){0};store_grant=(risc_runtime_capability_v1){0};radio_acquired=preferences_acquired=waterfall_uncertain=false;waterfall_enabled=false;trace_capture_seen=trace_cleanup_seen=false;waterfall_status=WATERFALL_STOPPED;
 waterfall_preferences=(risc_runtime_capability_v1){.struct_size=sizeof(waterfall_preferences)};if(runtime->acquire(RISC_KEY_VALUE_CAPABILITY,1,1,&waterfall_preferences)){preferences_acquired=true;preferences=waterfall_preferences.api;}
 capture_requested=input_gap=input_waiting=capture_error=owned=uncertain=running=frozen=store_acquired=lab_edit=cursor_visible=contact_down=contact_plot=contact_drag=contact_moved=started=false;dirty=urgent_draw=true;receiver_extended=false;
#ifdef PORTABLE_RADIO_CONTINUOUS_CAPTURE
 capture_retry_reset();capture_ok_count=capture_fault_count=0;
#endif
 pending_save=load_errors=0;storage_discard_confirm=false;page=PAGE_MAIN;
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 view=list_scroll=0;
 text_client=(portable_text_client){0};text_state=(risc_text_entry_state_v1){0};text_active=text_closing=text_home=home_exit_requested=home_refusal_pending=shared_keyboard=false;text_return_page=PAGE_MAIN;
#else
 view=list_scroll=key_page=key_choice=0;
#endif
 edit_slot=undo_slot=-1;message="READY / RF OFF";store_message=toast_message=NULL;last_pcm_at=rendered=recorded_transform=toast_until=painted=0;sample_rate=PREFERRED_RATE;pill_w=pill_h=0;controls_scroll=controls_touch_y=controls_touch_scroll=0;contact_controls=false;
 waterfall_log("SDR app enter");
 RF_STARTUP_STEP("preferences",restore());
 RF_STARTUP_STEP("signatures",signature_restore());
 signature_mode=prefs.background_mode;manual_room=prefs.manual_room;
 RF_STARTUP_STEP("events",event_restore();if(temporal_retained())retain());
 RF_STARTUP_STEP("fingerprints",cfa_restore();if(temporal_retained())retain());
 RF_STARTUP_STEP("dsp",configure_dsp());
 build_palette();set_page(PAGE_MAIN);
 RF_STARTUP_STEP("receiver",toggle());
 if(store_message)notify(store_message);
 waterfall_log("SDR startup ready");
 for(;;){
  if(waterfall_uncertain){waterfall_drain();uncertain=owned=running=false;}
  if(temporal_retained())retain();
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
  if(text_client.retained)return;
  if(home_refusal_pending){
   /* A refused Home must never checkpoint another service or later save the
    * cancelled draft. Pause locally and mark records unread until the user
    * explicitly retries storage; a fresh Home remains immediately available. */
   home_refusal_pending=false;started=false;
   prefs=rf_preferences_default();memset(labels,0,sizeof(labels));
   load_errors=(uint16_t)((1u<<(RF_LABEL_MAX+1u))-1u);store_message="SAVED DATA UNREAD / RETRY";
   memset(signatures,0,sizeof(signatures));memset(signature_means,0,sizeof(signature_means));
   signature_errors=255;signature_mode=0;manual_room=-1;rf_room_reset(&room_tracker);
   memset(&event_library,0,sizeof(event_library));event_library.identity=prefs.identity;
   rt_files_init(&event_files,event_files.api);memset(&event_neural,0,sizeof(event_neural));
   rt_segment_reset(&event_segment);memset(&event_match,0,sizeof(event_match));event_match.selected=-1;
   memset(&cfa_bank,0,sizeof(cfa_bank));cfa_loaded=false;cfa_failed=true;
   cfa_room.slot=cfa_event.slot=-1;cfa_manual_name[0]=0;
   configure_dsp();build_palette();set_page(PAGE_MAIN);notify("EXIT FAILED / RETRY HOME");
  }
  if(text_active){
   text_step();
   if(text_client.retained)return;
   if(temporal_retained())retain();
   if(text_home){text_home=false;if(request_text_home())break;}
   /* Shared presentation never gates receive/analysis. Preserve the current
    * foreground capture policy while logical input or frame close is pending. */
   if(text_active){if(running)capture();if(running){temporal_tick();cfa_apply();}if(!temporal_retained())event_neural_tick();}
   if(text_client.retained)return;
   if(temporal_retained())retain();
   if(text_active)runtime->yield_ms(running?1:10);
   continue;
  }
#endif
#ifdef PORTABLE_RF_SHARED_CANVAS
  if(!rf_refresh_logical_geometry()){
#ifdef PORTABLE_NATIVE_CUSTODY_FENCE
   if(portable_adapter_retained())return;
#endif
   break;
  }
#endif
  normalize_monitor();
  uint32_t now=app->millis();if(dirty&&(!running||urgent_draw||(uint32_t)(now-painted)>=(paper?900u:100u))){draw();if(!utility_frame_pending)urgent_draw=false;}
  t5_app_input_t input={0};
  if(!app->poll(&input,running?1:30)){
#ifdef PORTABLE_ALARM_CLIENT
   if(portable_app_sleep_retained())return;
#endif
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
   if(home_exit_requested)break;
#endif
   if(!signature_exit_ready()||!temporal_exit_ready())continue;
   break;
  }
  if(waterfall_uncertain)continue;
  if(temporal_retained())retain();
  normalize_input(&input);
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
  if(input.exit_requested){if(portable_app_before_home())break;continue;}
  if(home_exit_requested){home_exit_requested=false;continue;}
#else
  if(input.exit_requested){if(cfa_learning_kind){notify("SAVE OR CANCEL LEARNING");set_page(PAGE_SHARED_CAPTURE);continue;}stop();if(signature_exit_ready()&&temporal_exit_ready())break;continue;}
#endif
  if(input.buttons&T5_APP_BUTTON_BACK){if(shared_back())continue;
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
   if(page==PAGE_KEYBOARD)keyboard_cancel();else
#endif
   if(page==PAGE_EVENT_CAPTURE){if(event_armed||event_training.ready)notify("SAVE OR CANCEL THE WINDOW");else set_page(PAGE_EVENT_LABEL);}else if(page==PAGE_EVENT_EXAMPLES)set_page(PAGE_EVENT_LABEL);else if(page==PAGE_EVENT_LABEL)set_page(PAGE_EVENTS);else if(page==PAGE_EVENTS||page==PAGE_SIGNATURES||page==PAGE_RECEIVER)set_page(PAGE_CONTROLS);else if(page==PAGE_SIGNATURE_EDIT)set_page(PAGE_SIGNATURES);else if(page!=PAGE_MAIN){list_scroll=0;set_page(PAGE_MAIN);}else if(lab_edit){lab_edit=false;set_page(PAGE_MAIN);}else if(request_root_exit())break;
  continue;
  }
  now=app->millis();if(event_slot>=0&&(uint32_t)(now-last_event_at)>2000u){event_slot=-1;dirty=true;}if(toast_message&&(int32_t)(now-toast_until)>=0){toast_message=NULL;undo_slot=-1;dirty=true;}
  normalize_monitor();
  bool consumed=process_contact(),toggle_requested=false,freeze_requested=false;
  uint32_t buttons=input.buttons;if(buttons||input.tapped||consumed)urgent_draw=true;
  if(page==PAGE_MAIN){if(buttons&T5_APP_BUTTON_CONFIRM)toggle_requested=true;else if(buttons&(T5_APP_BUTTON_LEFT|T5_APP_BUTTON_RIGHT)){view=(view+(buttons&T5_APP_BUTTON_LEFT?2u:1u))%3;list_scroll=0;lab_edit=false;set_page(PAGE_MAIN);}else if(buttons&T5_APP_BUTTON_DOWN)freeze_requested=true;}
  else if(page>=PAGE_SHARED)shared_buttons(buttons);
  else if(page==PAGE_CONTROLS){if(buttons&(T5_APP_BUTTON_UP|T5_APP_BUTTON_LEFT))controls_move(controls_scroll-CONTROLS_ROW_HEIGHT);else if(buttons&(T5_APP_BUTTON_DOWN|T5_APP_BUTTON_RIGHT))controls_move(controls_scroll+CONTROLS_ROW_HEIGHT);}
  else if(page==PAGE_RECEIVER){if(buttons&(T5_APP_BUTTON_UP|T5_APP_BUTTON_LEFT)){if(receiver_scroll)receiver_scroll--;dirty=true;}else if(buttons&(T5_APP_BUTTON_DOWN|T5_APP_BUTTON_RIGHT)){if(receiver_scroll+3<RF_RECEIVER_ROWS)receiver_scroll++;dirty=true;}}
  else if(page==PAGE_LABEL&&(buttons&T5_APP_BUTTON_CONFIRM))save_label();
#ifndef PORTABLE_RF_SHARED_TEXT_INPUT
  else if(page==PAGE_KEYBOARD){if(buttons&(T5_APP_BUTTON_LEFT|T5_APP_BUTTON_UP))key_choice=key_choice?key_choice-1:PWK_COUNT-1;else if(buttons&(T5_APP_BUTTON_RIGHT|T5_APP_BUTTON_DOWN))key_choice=(key_choice+1)%PWK_COUNT;else if(buttons&T5_APP_BUTTON_CONFIRM)keyboard_activate(key_choice);if(buttons)dirty=true;}
#endif
  if(input.tapped&&!consumed&&tap_action(ui_unx(input.touch_x),ui_uny(input.touch_y),&toggle_requested,&freeze_requested))break;
  if(temporal_retained())retain();
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
  if(text_client.retained)return;
#endif
  if(freeze_requested)freeze();else if(toggle_requested)toggle();if(running)capture();if(running){temporal_tick();cfa_apply();}
  if(!input.buttons&&!input.tapped&&!contact_down&&!consumed)event_neural_tick();
 }
 stop();
#ifdef PORTABLE_RF_SHARED_TEXT_INPUT
 if(!home_exit_requested)persist();
#else
 persist();
#endif
 if(event_data_scope.retained)retain();
 event_files.api=NULL;waterfall_release(&waterfall_grant,&radio_acquired);waterfall_radio=NULL;if(store_acquired&&!runtime->release(&store_grant))retain();store_acquired=false;storage=NULL;waterfall_release(&waterfall_preferences,&preferences_acquired);preferences=NULL;if(rf_bulk_allocated)app->psram_free(rf_bulk);rf_bulk=NULL;waterfall_log("SDR app exit");
}

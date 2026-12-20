#include "T5AppApi.h"
#include "utility_frame.h"
#include "RiscRuntimeV1.h"
#include "RiscBluetoothSensorsV1.h"
#include "PortableTextInputClient.h"
#ifdef PORTABLE_TEXT_INPUT_POLICY
#include "PortableTextInputPolicy.h"
#include "RiscRuntimeHostControlV1.h"
static portable_text_checkpoint_client name_checkpoint;
static bool name_policy_continuity,name_policy_exit;
#endif
#include "ble_sensor_names.h"
#include "PortableRadioSession.h"
#include "PortableRadioPolicy.h"
#include "PortableNovaUi.h"
#include "PortableAppSleep.h"
#include "ble_scan_model.h"
#include "PaperPresentation.h"
#include "PortableBluetoothControl.h"
#ifdef BLE_SCANNER_COMPACT_COLOR_ONLY
/* The Watch target has only its 240x240 RGB565 panel. Do not retain the
 * unrelated portrait renderer in this explicitly selected product profile. */
static const paper_presentation *const paper=NULL;
#else
__attribute__((weak)) const paper_presentation *paper_presentation_get(void){return NULL;}
static const paper_presentation *paper;
#endif
static bool paper_enable_needed;
#include <stdio.h>
#ifndef PORTABLE_APP_OWNS_TOUCH_CHROME
#error "BLE Scanner requires application-owned touch chrome"
#endif
#ifndef PORTABLE_RETURN_APP
#error "BLE Scanner requires an explicit launcher return destination"
#endif
static const t5_app_api_v1 *app;
static const risc_runtime_api_v1 *runtime;
static const risc_bluetooth_sensors_v1 *host;
static risc_runtime_capability_v1 grant;
static uint64_t token;
static ble_scan scan;
static bool acquired,uncertain,dirty,detail,sensors,restore_failed;
static unsigned selected,scroll,detail_scroll;
static bool contact_down,contact_list,contact_moved;
static int contact_y;
static const char *message;
static unsigned detail_index;
static portable_text_client name_client;
static risc_text_entry_state_v1 name_state;
static bool name_closing,name_home_return;
static unsigned name_draft_index;
static uint32_t copied_at;
static bool naming,name_save_failed;
static char aliases[BLE_MAX_DEVICES][BLE_ALIAS_MAX+1],editing[BLE_ALIAS_MAX+1];
static int8_t alias_state[BLE_MAX_DEVICES]; /* 0 unloaded, 1 valid, -1 failed */
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
#include "utility_preference_atomic.h"
static utility_preference_atomic name_preference,radio_preference;
static uint8_t name_draft_type,name_draft_address[6];
static bool ble_preference_alive(void *unused){(void)unused;return !uncertain&&!name_client.retained;}
static void ble_preference_retain(void *unused){(void)unused;uncertain=true;name_client.retained=true;(void)portable_text_client_retain(&name_client);}
static bool name_preference_close(void){return utility_preference_cancel(&name_preference)!=RISC_ATOMIC_RETAINED;}
#endif
static unsigned indexes(unsigned out[BLE_MAX_DEVICES]);
static void normalize_results(void);
static unsigned visible_rows(void){return paper?(unsigned)(app->screen_height()-256)/88u:3u;}
static void load_alias(unsigned i){
 risc_runtime_capability_v1 g={.struct_size=sizeof(g)};
 if(!runtime->acquire(RISC_KEY_VALUE_CAPABILITY,1,1,&g)){alias_state[i]=-1;return;}
 ble_device*d=&scan.devices[i];int rc=ble_alias_load(g.api,d->address_type,d->address,aliases[i]);
 if(!runtime->release(&g)){uncertain=true;runtime->diagnostic("BLE name grant retained");for(;;)runtime->yield_ms(50);}
 alias_state[i]=rc<0?-1:1;
}
static bool active(void){return scan.phase==BLE_STARTING||scan.phase==BLE_SCANNING;}
static void retain(void){runtime->diagnostic("BLE cleanup-unconfirmed; invocation retained");for(;;)runtime->yield_ms(50);}
static void name_step(void);
static void name_retain(void){uncertain=true;name_client.retained=true;}
/* Radio custody is independent of the modal host. Alarm attention may check
 * it while naming; app launch/handoff is fenced separately below. */
bool portable_radio_services_safe(void){return !uncertain;}
bool portable_app_before_launch(const char *destination){
 (void)destination;
 return !uncertain
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
  &&!name_preference.grant.api&&!radio_preference.grant.api
#endif
  &&!naming&&!name_home_return&&!name_client.active&&!name_client.acquired&&!name_client.suspended&&!name_client.retained;
}
bool portable_radio_suspend(void){
 if(uncertain||name_client.retained)return false;
 /* A refused close keeps the same token and grant. Retry that cleanup only:
  * returning to the adapter would make a transient refusal terminal, while
  * ordinary input, background capture or rendering cannot run with uncertain
  * controller custody. A permanent refusal retains this invocation's stack. */
 if(token){
  while(!host->close(host->context,token)){uncertain=true;runtime->yield_ms(50);}
  token=0;uncertain=false;
  risc_ble_sensor_status_v1 state={.struct_size=sizeof(state)};
  if(host->status(host->context,&state)&&state.restore_failed){restore_failed=true;message="Bluetooth restore failed";}
 }
 if(acquired){
  while(!runtime->release(&grant)){uncertain=true;runtime->yield_ms(50);}
  uncertain=false;acquired=false;grant=(risc_runtime_capability_v1){0};host=NULL;
 }
 if(active()){scan.phase=BLE_COMPLETE;if(!restore_failed)message="Paused - tap Scan";}
 dirty=true;return true;
}
static void stop(void){if(!portable_radio_suspend())retain();}
static bool policy_allowed(void){
 risc_runtime_capability_v1 g={.struct_size=sizeof(g)};uint8_t flags=0;
 if(!runtime->acquire(RISC_KEY_VALUE_CAPABILITY,1,1,&g)){message="Radio settings unavailable";return false;}
 bool ok=portable_radio_load(g.api,&flags);
 if(!runtime->release(&g)){uncertain=true;retain();}
 if(!ok){message="Radio settings unreadable";return false;}
 if(flags&PORTABLE_RADIO_AIRPLANE){message="Turn off Airplane mode";return false;}
 if(!(flags&PORTABLE_RADIO_BLUETOOTH)){paper_enable_needed=paper!=NULL;message=paper?"Tap Enable Bluetooth":"Enable Bluetooth in controls";return false;}
 paper_enable_needed=false;
 return true;
}
static void start_scan(void){
 if(active()){stop();if(!restore_failed)message="Stopped";return;}
 if(!policy_allowed()){dirty=true;return;}
 restore_failed=false;
 grant=(risc_runtime_capability_v1){.struct_size=sizeof(grant)};
 if(!runtime->acquire(RISC_BLUETOOTH_SENSORS_CAPABILITY,1,0,&grant)){message="Bluetooth unavailable";dirty=true;return;}
 acquired=true;host=grant.api;
 if(!host||host->api_version!=1||host->struct_size<sizeof(*host)||!host->open||!host->close||!host->poll||!host->status||!host->device){message="Scanner driver update needed";stop();return;}
 if(!host->open(host->context,&token)||!token){message="Bluetooth busy - retry";stop();return;}
 scan=(ble_scan){.phase=BLE_STARTING};memset(aliases,0,sizeof(aliases));memset(alias_state,0,sizeof(alias_state));selected=scroll=detail_scroll=0;detail=naming=name_save_failed=false;message="Starting scan";dirty=true;
}
static bool navigate_back(void){
 if(naming){name_state.state=RISC_TEXT_ENTRY_CANCELLED;name_closing=true;name_step();return true;}
 if(detail){detail=name_save_failed=false;dirty=true;return true;}
 stop();
 if(!runtime->request_launch||!runtime->request_launch(PORTABLE_RETURN_APP)){message="Return failed - retry";dirty=true;return true;}
 return false;
}
static void pump(void){
 if(!active())return;
 unsigned before[BLE_MAX_DEVICES],old_count=indexes(before),old_index=selected<old_count?before[selected]:BLE_MAX_DEVICES;
 bool ok=host->poll(host->context,token,6);risc_ble_sensor_status_v1 state={.struct_size=sizeof(state)};
 if(!host->status(host->context,&state)||state.count>BLE_MAX_DEVICES){scan.phase=BLE_ERROR;strcpy(scan.error,"Sensor state unavailable");}
 else{
  copied_at=app->millis();scan.phase=state.state;scan.count=state.count;scan.dropped=state.dropped;scan.malformed=state.malformed;
  memcpy(scan.error,state.error,sizeof(scan.error));scan.error[sizeof(scan.error)-1]=0;
  for(unsigned i=0;i<scan.count;i++){
   if(!host->device(host->context,i,&scan.devices[i])){scan.phase=BLE_ERROR;strcpy(scan.error,"Sensor result unavailable");break;}
   if(scan.devices[i].reading_count>RISC_BLE_MAX_READINGS||scan.devices[i].service_count>8||scan.devices[i].payload_size>31||scan.devices[i].address_type>3){scan.phase=BLE_ERROR;strcpy(scan.error,"Invalid sensor result");scan.count=i;break;}
   scan.devices[i].name[sizeof(scan.devices[i].name)-1]=0;
   if(!alias_state[i])load_alias(i);
  }
  if(!ok&&scan.phase!=BLE_ERROR){scan.phase=BLE_ERROR;strcpy(scan.error,"Sensor scan failed");}
 }
 unsigned after[BLE_MAX_DEVICES],count=indexes(after);for(unsigned i=0;i<count;i++)if(after[i]==old_index){selected=i;break;}
 normalize_results();
 if(scan.phase==BLE_ERROR||scan.phase==BLE_COMPLETE){
  const char*result=scan.phase==BLE_ERROR?scan.error:scan.dropped?"32 saved - result list full":"Scan complete";
  stop();if(!restore_failed)message=result;
 }else if(scan.phase==BLE_SCANNING)message=scan.dropped?"32 saved - more devices seen":"Passive scan - 15 seconds";
 dirty=true;
}
static bool visible(unsigned i){return !sensors||scan.devices[i].bthome;}
static unsigned indexes(unsigned out[BLE_MAX_DEVICES]){
 unsigned n=0;for(unsigned named=1;;named--){for(unsigned i=0;i<scan.count;i++)if(visible(i)&&((aliases[i][0]!=0)==(named!=0)))out[n++]=i;if(!named)break;}return n;
}
static void begin_name(void){
 if(detail_index>=scan.count||naming)return;
 stop();
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
 char key[16];ble_device *d=&scan.devices[detail_index];ble_alias_key(d->address_type,d->address,key);
 int opened=utility_preference_begin(&name_preference,runtime,key,ble_preference_alive,ble_preference_retain,NULL);
 if(opened!=PORTABLE_PREFERENCE_READY){(void)utility_preference_finish(&name_preference,opened);message="Name settings unavailable";dirty=true;return;}
 name_draft_type=d->address_type;memcpy(name_draft_address,d->address,6);
 char prior[BLE_ALIAS_MAX+1]={0};
 /* Preserve the existing explicit repair action for unreadable aliases.
  * The editor starts blank, but the intent still binds the exact captured raw
  * prior bytes, rather than pretending corrupt data was absent. */
 if(name_preference.edit.present&&!ble_alias_decode(d->address_type,d->address,name_preference.edit.expected,name_preference.edit.expected_size,prior))prior[0]=0;
 if(!name_save_failed||name_draft_index!=detail_index)memcpy(editing,prior,sizeof(editing));
#else
 if(!name_save_failed||name_draft_index!=detail_index)memcpy(editing,aliases[detail_index],sizeof(editing));
#endif
 name_draft_index=detail_index;name_closing=false;
 name_state=(risc_text_entry_state_v1){.struct_size=sizeof(name_state)};
#ifdef PORTABLE_TEXT_INPUT_POLICY
 name_checkpoint=(portable_text_checkpoint_client){0};name_policy_continuity=name_policy_exit=false;
#endif
 int32_t rc=portable_text_client_begin(&name_client,runtime,"Sensor name",editing,sizeof(editing));
 if(rc==RISC_TEXT_ENTRY_RETAINED||name_client.retained){name_retain();return;}
 if(rc!=RISC_TEXT_ENTRY_OK){
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
  (void)name_preference_close();
#endif
  message="Text input unavailable";detail_scroll=0;dirty=true;return;}
 naming=true;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 rc=portable_text_checkpoint_enable(&name_client,&name_checkpoint);
 if(name_client.retained){name_retain();return;}
 if(rc!=RISC_TEXT_ENTRY_OK){name_closing=true;name_state.state=RISC_TEXT_ENTRY_CANCELLED;message="Text input unavailable";}
#endif
}
static bool name_storage_live(void){
 if(portable_text_client_live(&name_client))return true;
 name_retain();return false;
}
#ifndef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
static int32_t name_storage_get(void *context,const char *key,void *data,uint32_t capacity,uint32_t *size){
 if(!name_storage_live())return RISC_KEY_VALUE_CONTEXT;
 const risc_key_value_v1 *source=context;
 int32_t rc=source->get(source->context,key,data,capacity,size);
 return name_storage_live()?rc:RISC_KEY_VALUE_CONTEXT;
}
static int32_t name_storage_put(void *context,const char *key,const void *data,uint32_t size){
 if(!name_storage_live())return RISC_KEY_VALUE_CONTEXT;
 const risc_key_value_v1 *source=context;
 int32_t rc=source->put(source->context,key,data,size);
 return name_storage_live()?rc:RISC_KEY_VALUE_CONTEXT;
}
static void name_storage_retain(void){
 (void)portable_text_client_retain(&name_client);name_retain();
}
#endif
static void save_name(void){
 /* The service token and grant have closed and the app presenter is restored
  * before any domain storage access. Guard every KV boundary independently:
  * an apparently successful write must not trigger readback after revocation. */
 if(!name_storage_live())return;
 unsigned start=0,end=(unsigned)strlen(editing);while(start<end&&editing[start]==' ')start++;while(end>start&&editing[end-1]==' ')end--;
 for(unsigned i=0;i<end-start;i++)editing[i]=editing[start+i];
 editing[end-start]=0;
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
 uint8_t bytes[40];
 bool encoded=ble_alias_encode(name_draft_type,name_draft_address,editing,bytes);
 int rc=encoded?utility_preference_submit(&name_preference,bytes,sizeof(bytes)):RISC_ATOMIC_INVALID;
 rc=utility_preference_finish(&name_preference,rc);bool ok=rc==RISC_ATOMIC_OK;
 if(rc==RISC_ATOMIC_RETAINED)return;
#else
 risc_runtime_capability_v1 g={.struct_size=sizeof(g)};bool ok=false;
 bool got=runtime->acquire(RISC_KEY_VALUE_CAPABILITY,1,1,&g);
 if(!name_storage_live())return;
 if(got){
  if(g.struct_size!=sizeof(g)||!g.api||!g.slot||!g.generation){name_storage_retain();return;}
  const risc_key_value_v1 *source=g.api;
  if(source->api_version==1&&source->struct_size>=sizeof(*source)&&source->get&&source->put){
   risc_key_value_v1 checked={1,sizeof(checked),(void *)source,name_storage_get,name_storage_put};
   ble_device*d=&scan.devices[detail_index];ok=ble_alias_save(&checked,d->address_type,d->address,editing);
   if(!name_storage_live())return;
  }
  risc_runtime_capability_v1 released=g;
  bool closed=runtime->release(&released);
  if(!name_storage_live())return;
  if(!closed||released.struct_size!=sizeof(released)||released.api||released.slot||released.generation){name_storage_retain();return;}
 }else if(g.api||g.slot||g.generation){name_storage_retain();return;}
#endif
 if(!ok){message="Name save unconfirmed";name_save_failed=true;detail_scroll=0;dirty=true;return;}
 memcpy(aliases[detail_index],editing,sizeof(editing));alias_state[detail_index]=1;name_save_failed=false;message=editing[0]?"Sensor name saved":"Sensor name cleared";
 unsigned list[BLE_MAX_DEVICES],n=indexes(list);for(unsigned i=0;i<n;i++)if(list[i]==detail_index){selected=i;break;}
 scroll=selected>=visible_rows()?selected-visible_rows()+1:0;dirty=true;
}
#ifdef PORTABLE_TEXT_INPUT_POLICY
static void name_policy(void){
 if(!name_checkpoint.pausing&&!name_checkpoint.paused){
  risc_text_entry_checkpoint_state_v1 snapshot={.struct_size=sizeof(snapshot)};
  int rc=portable_text_checkpoint_snapshot(&name_client,&name_checkpoint,&snapshot);
  if(rc!=RISC_TEXT_ENTRY_OK||name_client.retained)return;
  rc=portable_text_adapter_policy_prepare(snapshot.flags,&name_policy_continuity);
  if(rc<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
  if(!rc)return;
 }
 int rc=portable_text_checkpoint_pause_mode(&name_client,&name_checkpoint,name_policy_continuity);
 if(rc!=RISC_TEXT_ENTRY_OK||name_client.retained)return;
 uint32_t flags=0;int policy=portable_text_adapter_policy_apply(name_policy_continuity,&flags);
 if(policy<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
 if(name_client.retained)return;
 if(policy>0){name_policy_exit=true;name_state.state=RISC_TEXT_ENTRY_CANCELLED;name_closing=true;return;}
 (void)portable_text_checkpoint_resume(&name_client,&name_checkpoint,flags);
}
#endif
static void name_step(void){
 int32_t rc;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 if(name_client.retained)return;
 if(portable_text_adapter_policy_capture()<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
 int exit_pending=portable_text_adapter_exit_pending();
 if(exit_pending<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
 if(exit_pending){name_policy_exit=true;name_state.state=RISC_TEXT_ENTRY_CANCELLED;name_closing=true;}
 if(!name_closing&&(name_checkpoint.pausing||name_checkpoint.paused)){
  int attention=portable_text_adapter_attention();
  if(attention<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
  if(!attention){name_policy();return;}
  name_state.state=RISC_TEXT_ENTRY_CANCELLED;name_closing=true;
 }
#endif
 if(!name_closing){
  rc=portable_text_client_poll(&name_client,&name_state);
#ifdef PORTABLE_TEXT_INPUT_POLICY
  if(name_client.retained)return;
  if(portable_text_adapter_policy_capture()<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
#endif
  if(rc==RISC_TEXT_ENTRY_AGAIN)return;
  if(rc==RISC_TEXT_ENTRY_RETAINED||name_client.retained){name_retain();return;}
  if(rc!=RISC_TEXT_ENTRY_OK){name_state.state=RISC_TEXT_ENTRY_CANCELLED;message="Text input unavailable";}
  else if(name_state.state==RISC_TEXT_ENTRY_EDITING){
#ifdef PORTABLE_TEXT_INPUT_POLICY
   name_policy();
#endif
   return;
  }
  name_closing=true;
 }
#ifdef PORTABLE_TEXT_INPUT_POLICY
 exit_pending=portable_text_adapter_exit_pending();
 if(exit_pending<0){(void)portable_text_client_retain(&name_client);name_retain();return;}
 if(exit_pending||risc_runtime_exit_requested_v1(runtime)){name_policy_exit=true;name_state.state=RISC_TEXT_ENTRY_CANCELLED;}
 if(!name_storage_live())return;
#endif
 rc=portable_text_client_close(&name_client);
 if(rc==RISC_TEXT_ENTRY_AGAIN)return;
 if(rc!=RISC_TEXT_ENTRY_OK||name_client.retained){name_retain();return;}
 naming=name_closing=false;dirty=true;
#ifdef PORTABLE_TEXT_INPUT_POLICY
 name_home_return=name_policy_exit||(name_state.flags&RISC_TEXT_ENTRY_HOME_CANCEL)!=0;
 name_home_return|=risc_runtime_exit_requested_v1(runtime);
 if(!name_storage_live())return;
 if(name_home_return)name_state.state=RISC_TEXT_ENTRY_CANCELLED;
#else
 name_home_return=(name_state.flags&RISC_TEXT_ENTRY_HOME_CANCEL)!=0;
#endif
 if(name_state.state==RISC_TEXT_ENTRY_ACCEPTED){
  unsigned n=0;while(n<sizeof(name_state.text)&&name_state.text[n]){
   unsigned char c=(unsigned char)name_state.text[n];if(c<32||c>126)break;n++;
  }
  if(n>=sizeof(editing)||name_state.text[n]){
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
   (void)name_preference_close();
#endif
   message="Invalid sensor name";return;}
  memset(editing,0,sizeof(editing));memcpy(editing,name_state.text,n);save_name();
 }else{
#ifdef PORTABLE_UTILITIES_ATOMIC_PREFERENCES
  if(!name_preference_close())return;
#endif
  name_save_failed=false;message="Name cancelled";}
}
static void address(const ble_device*d,char out[32]){snprintf(out,32,"%02X:%02X:%02X:%02X:%02X:%02X",d->address[5],d->address[4],d->address[3],d->address[2],d->address[1],d->address[0]);}
static unsigned detail_count(void);
static void move(int delta){
 if(detail){int n=(int)detail_scroll+delta;unsigned count=detail_count(),rows=paper?11u:6u;int max=count>rows?(int)(count-rows):0;detail_scroll=(unsigned)(n<0?0:n>max?max:n);dirty=true;return;}
 unsigned list[BLE_MAX_DEVICES],n=indexes(list);if(!n)return;
 int next=(int)selected+delta;selected=(unsigned)(next<0?0:next>=(int)n?(int)n-1:next);
 if(selected<scroll)scroll=selected;
 if(selected>=scroll+visible_rows())scroll=selected-visible_rows()+1;
 dirty=true;
}
static bool drag(void){
 t5_app_contact_t sample={0};if(!app->touch_contact(&sample))return false;
#ifndef BLE_SCANNER_DEPLOYED_X4
 sample.x=(uint16_t)utility_color_x(app,sample.x);sample.y=(uint16_t)utility_color_y(app,sample.y);
#endif
 if(sample.down){
  if(!contact_down){contact_down=true;contact_list=sample.y>=60&&sample.y<196;contact_moved=false;contact_y=sample.y;}
  else if(contact_list){int dy=sample.y-contact_y;if(dy>=20||dy<=-20){move(dy<0?1:-1);contact_y=sample.y;contact_moved=true;}}
  return contact_list&&contact_moved;
 }
 bool consumed=contact_down&&contact_list&&contact_moved;contact_down=contact_list=contact_moved=false;return consumed;
}
static uint32_t age_seconds(uint32_t age){uint32_t elapsed=app->millis()-copied_at;return (elapsed>UINT32_MAX-age?UINT32_MAX:age+elapsed)/1000;}
static void line(unsigned index,const char *s){
 if(index>=detail_scroll&&index<detail_scroll+6)portable_nova_text(1,12,61+(int)(index-detail_scroll)*21,216,s,NOVA_TEXT);
}
static void scrollbar(unsigned first,unsigned visible_rows,unsigned total,int y,int height){
 if(total<=visible_rows)return;
 int size=height*(int)visible_rows/(int)total;if(size<8)size=8;
 int top=(height-size)*(int)first/(int)(total-visible_rows);
 portable_nova_fill(236,y,2,height,NOVA_LINE);portable_nova_fill(236,y+top,2,size,NOVA_CYAN);
}
static unsigned detail_lines(void (*emit)(unsigned,const char*)){
 char text[96];
  ble_device*d=&scan.devices[detail_index];unsigned row=0;
  if(name_save_failed||(message&&!strcmp(message,"Text input unavailable")))emit(row++,message);
  emit(row++,aliases[detail_index][0]?aliases[detail_index]:d->name[0]?d->name:"Unnamed device");
  if(alias_state[detail_index]<0)emit(row++,"Saved name unavailable");
  address(d,text);emit(row++,text);
  snprintf(text,sizeof(text),"%s address",(d->address_type&1)?"Random":"Public");emit(row++,text);
  if(d->rssi==127)snprintf(text,sizeof(text),"Signal unavailable");else snprintf(text,sizeof(text),"Signal %d dBm",d->rssi);emit(row++,text);
  snprintf(text,sizeof(text),"Seen %lu s ago / %lu reports",(unsigned long)(age_seconds(d->seen_age_ms)),(unsigned long)d->reports);emit(row++,text);
  for(unsigned i=0;i<d->service_count;i++){snprintf(text,sizeof(text),"Service 0x%04X",d->services[i]);emit(row++,text);}
  if(d->has_company){snprintf(text,sizeof(text),"Manufacturer 0x%04X",d->company);emit(row++,text);}
  if(d->bthome){snprintf(text,sizeof(text),"Sensor sample %lu s ago",(unsigned long)(age_seconds(d->measurement_age_ms)));emit(row++,text);}
  if(d->bthome)emit(row++,d->bthome_version!=2?"BTHome version unsupported":d->encrypted?"BTHome: encrypted":d->measurement_invalid?"Invalid sensor sample":"BTHome v2 open readings");
  if(d->measurement_partial)emit(row++,"Some readings unsupported");
  for(unsigned i=0;i<d->reading_count;i++){
   risc_ble_reading_v1*r=&d->readings[i];
   if(r->metric==RISC_TELEMETRY_BATTERY_PERCENT)snprintf(text,sizeof(text),"Battery %ld %%",(long)r->value);
   else if(r->metric==RISC_TELEMETRY_TEMPERATURE_CENTIC){int v=r->value;snprintf(text,sizeof(text),"Temperature %s%d.%02d C",v<0?"-":"",v<0?-v/100:v/100,v<0?-v%100:v%100);}
   else if(r->metric==RISC_TELEMETRY_HUMIDITY_CENTIPERCENT)snprintf(text,sizeof(text),"Humidity %ld.%02ld %%",(long)(r->value/100),(long)(r->value%100));
   else if(r->metric==RISC_TELEMETRY_PRESSURE_CENTIHPA)snprintf(text,sizeof(text),"Pressure %ld.%02ld hPa",(long)(r->value/100),(long)(r->value%100));
   else if(r->metric==RISC_TELEMETRY_ILLUMINANCE_CENTILUX)snprintf(text,sizeof(text),"Light %ld.%02ld lx",(long)(r->value/100),(long)(r->value%100));
   else if(r->metric==RISC_TELEMETRY_VOLTAGE_MV)snprintf(text,sizeof(text),"Voltage %ld mV",(long)r->value);
   else if(r->metric==RISC_TELEMETRY_CHARGING)snprintf(text,sizeof(text),"Charging: %s",r->value?"Yes":"No");else continue;
   emit(row++,text);
  }
  emit(row++,"Readings are unverified broadcasts");
  if(d->address_type&1)emit(row++,"Name follows this address only");
  emit(row++,"Raw advertising bytes:");
  for(unsigned i=0;i<d->payload_size;i+=8){unsigned at=0;for(unsigned j=i;j<d->payload_size&&j<i+8;j++)at+=(unsigned)snprintf(text+at,sizeof(text)-at,"%02X ",d->payload[j]);emit(row++,text);}
 return row;
}
static void count_line(unsigned n,const char*s){(void)n;(void)s;}
static unsigned detail_count(void){return detail&&detail_index<scan.count?detail_lines(count_line):0;}
/* Result counts, row hit targets and selection advance together even when
 * the display cannot accept a frame. Rendering never repairs list state. */
static void normalize_results(void){
 unsigned list[BLE_MAX_DEVICES],n=indexes(list),rows=visible_rows();
 unsigned old_selected=selected,old_scroll=scroll,old_detail_scroll=detail_scroll;
 bool old_detail=detail;
 if(!n)selected=scroll=0;
 else{
  if(selected>=n)selected=n-1;
  if(scroll>=n)scroll=0;
  if(selected<scroll)scroll=selected;
  if(selected>=scroll+rows)scroll=selected-rows+1;
 }
 if(detail&&detail_index>=scan.count){detail=name_save_failed=false;detail_scroll=0;}
 unsigned lines=detail_count(),detail_rows=paper?11u:6u;
 if(detail&&detail_scroll>=lines)detail_scroll=lines>detail_rows?lines-detail_rows:0;
 if(selected!=old_selected||scroll!=old_scroll||detail_scroll!=old_detail_scroll||detail!=old_detail)dirty=true;
}
static void paper_draw(void);
static void draw(void){
 if(!utility_frame_begin(app))return;
 if(naming||name_client.retained)return;
 if(paper){paper_draw();return;}
 portable_nova_begin();portable_nova_header(detail?"SENSOR DETAILS":"BLE SCANNER");
 char text[80];unsigned list[BLE_MAX_DEVICES],n=indexes(list);
 if(detail&&detail_index<scan.count){
  unsigned row=detail_lines(line);
  dirty=false;
  scrollbar(detail_scroll,6,row,61,126);
  portable_nova_button(8,196,108,44,"Results",false);portable_nova_button(124,196,108,44,name_save_failed?"Retry name":"Name",false);
 }else{
  portable_nova_text(2,8,48,224,message?message:"Tap Scan to discover",NOVA_CAP);
  for(unsigned row=0;row<3&&row+scroll<n;row++){
   unsigned idx=row+scroll;ble_device*d=&scan.devices[list[idx]];char name[32];address(d,name);
   portable_nova_round(8,64+(int)row*44,224,42,5,idx==selected?NOVA_DIM:NOVA_LINE);
   portable_nova_text(1,14,67+(int)row*44,210,aliases[list[idx]][0]?aliases[list[idx]]:d->name[0]?d->name:name,NOVA_TEXT);
   if(d->rssi==127)snprintf(text,sizeof(text),"Signal unavailable");
   else snprintf(text,sizeof(text),"%s  %d dBm",d->bthome?"BTHome":d->service_count?"Services":"BLE",d->rssi);
   portable_nova_text(2,14,87+(int)row*44,210,text,NOVA_CAP);
  }
  if(!n){portable_nova_center(1,8,96,224,active()?"Listening...":"No devices in results",NOVA_TEXT);portable_nova_center(2,8,123,224,"Swipe down for radio controls",NOVA_CAP);}
  scrollbar(scroll,3,n,64,132);
  portable_nova_button(8,196,108,44,active()?"Stop":"Scan",false);portable_nova_button(124,196,108,44,sensors?"Sensors":"All devices",sensors);dirty=false;
 }
 app->present(false);
}
#include "ble_scanner_paper.inc"
void app_main(void){
 utility_frame_reset();
 app=t5_app_get_api(1);runtime=risc_runtime_get_api(1);
 if(!app||app->abi_version!=1||app->struct_size<offsetof(t5_app_api_v1,touch_contact)+sizeof(app->touch_contact)||!app->poll||!app->millis||!app->present||!app->screen_width||!app->screen_height||!app->set_back_exits_app||!app->touch_contact||!runtime||runtime->api_version!=1||runtime->struct_size<RISC_RUNTIME_CAPABILITIES_V1_SIZE||!runtime->acquire||!runtime->release||!runtime->yield_ms||!runtime->diagnostic)return;
#ifndef BLE_SCANNER_COMPACT_COLOR_ONLY
 paper=paper_presentation_get();
#endif
#ifdef BLE_SCANNER_DEPLOYED_X4
 /* Keep the deployed X4 fallback ABI for the modal-policy replay. */
 if((!paper&&(app->screen_width()!=240||app->screen_height()!=240))||(paper&&(!app->fill_rect||!app->draw_icon)))return;
#else
 if((!paper&&!utility_color_dimensions(app))||(paper&&(!app->fill_rect||!app->draw_icon)))return;
#endif
 paper_enable_needed=false;bp_down=false;
#ifdef PORTABLE_NATIVE_TIME_TOOLBAR
 bp_release_seen=false;
#endif
 scan=(ble_scan){0};grant=(risc_runtime_capability_v1){0};host=NULL;token=0;acquired=uncertain=detail=sensors=restore_failed=naming=false;selected=scroll=detail_scroll=detail_index=0;memset(aliases,0,sizeof(aliases));memset(alias_state,0,sizeof(alias_state));dirty=true;message="Tap Scan to discover";
 name_client=(portable_text_client){0};name_state=(risc_text_entry_state_v1){0};name_closing=name_save_failed=name_home_return=false;name_draft_index=0;
 contact_down=contact_list=contact_moved=false;contact_y=0;
 app->set_back_exits_app(false);uint32_t rendered=0;
 for(;;){
  if(name_client.retained)return;
  /* Home belongs to the caller after the shared modal has completely closed.
   * A clean app return lets Runtime restore its configured default. */
  if(name_home_return)break;
  if(naming){name_step();if(name_client.retained)return;if(naming)runtime->yield_ms(20);continue;}
  normalize_results();
  /* Retry the latest owed frame without waiting for another scan refresh. */
  if(utility_frame_pending||(paper?(dirty&&scan.phase!=BLE_STARTING&&(!active()||(uint32_t)(app->millis()-rendered)>=3000)):
     ((dirty&&(!active()||(uint32_t)(app->millis()-rendered)>=100))||(active()&&(uint32_t)(app->millis()-rendered)>=250)))){draw();if(!utility_frame_pending)rendered=app->millis();}
  t5_app_input_t input={0};if(!app->poll(&input,20)){if(portable_app_sleep_retained())return;break;}
  if(input.exit_requested)break;
  normalize_results();
  if(paper){if(!paper_input(&input))break;if(name_client.retained)return;if(!naming)pump();continue;}
#ifndef BLE_SCANNER_DEPLOYED_X4
  utility_color_input(app,&input);
#endif
  if((input.buttons&T5_APP_BUTTON_BACK)||(input.tapped&&portable_nova_hit(input.touch_x,input.touch_y,8,4,44,44))){if(!navigate_back())break;continue;}
  bool swiped=drag();
  if(input.buttons&T5_APP_BUTTON_UP)move(-1);
  if(input.buttons&T5_APP_BUTTON_DOWN)move(1);
  bool action=false;
  if(input.buttons&T5_APP_BUTTON_CONFIRM){if(detail)begin_name();else{unsigned list[BLE_MAX_DEVICES];if(indexes(list)){detail_index=list[selected];detail=true;detail_scroll=0;dirty=true;}else action=true;}}
  if(name_client.retained)return;
  if(naming)continue;
  if(input.tapped&&!swiped){int x=input.touch_x,y=input.touch_y;
   if(portable_nova_hit(x,y,8,196,108,44)){if(detail){detail=name_save_failed=false;dirty=true;}else action=true;}
   else if(portable_nova_hit(x,y,124,196,108,44)){if(detail)begin_name();else{sensors=!sensors;scroll=selected=0;dirty=true;}}
   else if(!detail&&portable_nova_hit(x,y,8,64,224,132)){unsigned list[BLE_MAX_DEVICES],n=indexes(list),i=scroll+(unsigned)(y-64)/44;if(i<n){selected=i;detail_index=list[i];detail=true;detail_scroll=0;dirty=true;}}
  }
  if(name_client.retained)return;
  if(naming)continue;
  if(action)start_scan();
  pump();
 }
 stop();app->set_back_exits_app(true);
}

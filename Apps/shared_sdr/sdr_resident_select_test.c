#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "RiscRuntimeV1.h"
#include "RiscResidentShellV1.h"
static bool native_custody_retained,sdr_resident_active,resident_ready;
static risc_resident_client_v1 resident;
static risc_runtime_api_v1 runtime;
static const risc_runtime_api_v1 *rt=&runtime,*native_custody_runtime=&runtime;
static bool identity_lost;
static unsigned calls,retains,mode;
const risc_runtime_api_v1 *risc_runtime_get_api(uint32_t v){return v==1&&!identity_lost?&runtime:NULL;}
static void portable_adapter_retain_silent(void){native_custody_retained=true;retains++;}
static int32_t checkpoint(uint64_t i,const risc_resident_request_v1 *r,risc_resident_reply_v1 *p){
 (void)i;(void)r;(void)p;assert(!"selection must not checkpoint");return -1;
}
static int32_t register_shell(uint64_t i,const risc_resident_callbacks_v1 *c){
 (void)i;(void)c;assert(!"selection must not register");return -1;
}
static int32_t run_foreground(uint64_t i,const char *p,risc_resident_result_v1 *r){
 (void)i;(void)p;(void)r;assert(!"selection must not run foreground");return -1;
}
static int32_t request_exit(uint64_t i){
 (void)i;assert(!"selection must not request exit");return -1;
}
static bool last_failure(uint64_t i,risc_resident_failure_v1 *r){
 (void)i;(void)r;assert(!"selection must not read failure");return false;
}
static bool getter(risc_resident_client_v1 *out){
 calls++;
 if(mode==0)return false;
 if(mode==1){out->role=99;return false;}
 if(mode==2){identity_lost=true;return false;}
 if(mode>=10){
  assert(out->struct_size==sizeof(*out));
  *out=(risc_resident_client_v1){0}; /* Real legacy Runtime denial. */
  switch(mode){
   case 10:break;
   case 11:out->api_version=1;break;
   case 12:out->invocation=7;break;
   case 13:out->role=RISC_RESIDENT_ROLE_FOREGROUND;break;
   case 14:out->reserved=1;break;
   case 15:out->register_shell=register_shell;break;
   case 16:out->run_foreground=run_foreground;break;
   case 17:out->checkpoint=checkpoint;break;
   case 18:out->request_foreground_exit=request_exit;break;
   case 19:out->last_failure=last_failure;break;
   case 20:out->struct_size=sizeof(*out)-1;break;
   case 21:identity_lost=true;break;
   case 22:native_custody_retained=true;break;
   case 23:out->struct_size=sizeof(*out);out->invocation=7;break;
   default:assert(0);
  }
  return false;
 }
 *out=(risc_resident_client_v1){.api_version=1,.struct_size=sizeof(*out),.invocation=7,
 .role=RISC_RESIDENT_ROLE_FOREGROUND,.checkpoint=checkpoint};
 if(mode==3)out->role=RISC_RESIDENT_ROLE_HOST;
 if(mode==4)out->checkpoint=NULL;
 if(mode==5)out->struct_size--;
 if(mode==6)out->reserved=1;
 if(mode==7)identity_lost=true;
 if(mode==8)native_custody_retained=true;
 if(mode==9){
  /* Actual Runtime exports these pointers for both roles. Each callback
   * checks invocation authority; pointer presence is not host authority. */
  out->register_shell=register_shell;out->run_foreground=run_foreground;
  out->request_foreground_exit=request_exit;out->last_failure=last_failure;
 }
 return true;
}
#ifdef SDR_REQUIRE_RESIDENT
#include "sdr_resident_required.inc"
#define CLEAN_REFUSAL false
#else
#include "sdr_resident_select.inc"
#define CLEAN_REFUSAL true
#endif
static void reset(void){
 runtime=(risc_runtime_api_v1){.api_version=1,.struct_size=sizeof(runtime),.resident_shell=getter};
 native_custody_retained=sdr_resident_active=resident_ready=identity_lost=false;
 resident=(risc_resident_client_v1){0};calls=retains=0;
}
int main(void){
 reset();runtime.struct_size=RISC_RUNTIME_RESIDENT_SHELL_V1_SIZE-1;
 assert(sdr_resident_select()==CLEAN_REFUSAL&&!sdr_resident_active&&!calls);
 reset();runtime.resident_shell=NULL;assert(sdr_resident_select()==CLEAN_REFUSAL&&!sdr_resident_active&&!calls);
 reset();mode=0;assert(sdr_resident_select()==CLEAN_REFUSAL&&!sdr_resident_active&&calls==1&&!retains);
 for(mode=1;mode<=8;mode++){
  reset();assert(!sdr_resident_select()&&!sdr_resident_active);
  assert(native_custody_retained&&retains==1);
  assert(!sdr_resident_select()&&calls==1&&retains==1);
 }
 reset();mode=10;
 assert(sdr_resident_select()==CLEAN_REFUSAL&&!sdr_resident_active&&!resident_ready&&calls==1&&!retains);
 assert(!resident.invocation&&!resident.checkpoint);
 for(mode=11;mode<=23;mode++){
  reset();assert(!sdr_resident_select()&&!sdr_resident_active&&!resident_ready);
  assert(native_custody_retained&&calls==1&&retains==1);
  assert(!resident.invocation&&!resident.checkpoint);
  assert(!sdr_resident_select()&&calls==1&&retains==1);
 }
 reset();mode=9;assert(sdr_resident_select()&&sdr_resident_active&&resident_ready);
 assert(resident.invocation==7&&resident.checkpoint==checkpoint&&!retains);
 assert(resident.register_shell==register_shell&&resident.run_foreground==run_foreground);
 assert(resident.request_foreground_exit==request_exit&&resident.last_failure==last_failure);
 reset();native_custody_retained=true;assert(!sdr_resident_select()&&!calls);
 reset();identity_lost=true;assert(!sdr_resident_select()&&!calls);
 puts("SDR resident selection: legacy, admission, malformed and retained cases PASS");
 return 0;
}

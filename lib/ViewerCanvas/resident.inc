/* Runtime is the only route to system controls. This client contains no Quick
 * view, controller, physical format, product selection or host implementation. */
#ifndef VIEWER_RESIDENT_CLIENT
#error Shared Viewer requires its explicit safe-boundary hook
#endif
__attribute__((visibility("default"))) const risc_resident_app_descriptor_v1_t
risc_resident_app_descriptor_v1={1,sizeof(risc_resident_app_descriptor_v1_t),RISC_RESIDENT_ROLE_FOREGROUND,0};

static bool resident_bind(void){
 resident=(risc_resident_client_v1){.struct_size=sizeof(resident)};
 resident_enabled=false;
 if(!HAS(rt,risc_runtime_api_v1,resident_shell))return true;
 bool found=rt->resident_shell(&resident);
 if(risc_runtime_get_api(1)!=rt){retained=exiting=true;return false;}
 if(!found){
  if(resident.api_version||resident.invocation||resident.role||resident.reserved||
     resident.register_shell||resident.run_foreground||resident.checkpoint||
     resident.request_foreground_exit||resident.last_failure||
     (resident.struct_size&&resident.struct_size!=sizeof(resident))){
   canvas_retain("Viewer: invalid absent resident client");return false;
  }
  return true;
 }
 if(resident.api_version!=1||resident.struct_size<sizeof(resident)||
    !resident.invocation||resident.role!=RISC_RESIDENT_ROLE_FOREGROUND||
    resident.reserved||!resident.checkpoint){
  canvas_retain("Viewer: invalid resident client");return false;
 }
 resident_enabled=true;return true;
}

static int32_t resident_call(uint32_t reason,uint32_t flags,uint32_t *reply_flags){
 risc_resident_request_v1 request={sizeof(request),reason,flags,0};
 risc_resident_reply_v1 reply={sizeof(reply),0};
 int32_t rc=resident.checkpoint(resident.invocation,&request,&reply);
 *reply_flags=0;
 if(risc_runtime_get_api(1)!=rt){retained=exiting=true;return RISC_RESIDENT_RETAINED;}
 if(rc==RISC_RESIDENT_RETAINED){canvas_retain("Viewer: resident custody retained");return rc;}
 const uint32_t allowed=reason==RISC_RESIDENT_CHECKPOINT_POLL?
  RISC_RESIDENT_REPLY_POLICY_REQUEST|RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED:
  RISC_RESIDENT_REPLY_REDRAW|RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED;
 if(reply.struct_size!=sizeof(reply)||reply.flags&~allowed||
    (rc!=RISC_RESIDENT_OK&&rc!=RISC_RESIDENT_EXIT&&reply.flags)){
  canvas_retain("Viewer: invalid resident reply");return RISC_RESIDENT_RETAINED;
 }
 if(rc==RISC_RESIDENT_OK)*reply_flags=reply.flags;
 return rc;
}

int canvas_checkpoint(bool controller_active){
 if(!canvas_alive())return -1;
 if(controller_active)activity=true;
 if(!resident_enabled)return 0;
 /* poll() also runs within model parsing and rasterization. Only this explicit
  * boundary may transfer focus; neither a storage stream nor a submitted or
  * writable provider frame may cross it. The renderer's private buffers live. */
 if(stream||source_stream||model_bytes)return 0;
 pump();if(retained)return -1;
 if(controls_requested||policy_requested){
  /* A moving camera continually supplies newer frames. Freeze that producer
   * at this application boundary and drain its last coalesced snapshot, so a
   * controls request cannot starve while motion remains held. */
  uint32_t at=now();
  if(exiting){canvas_retain("Viewer: resident clock unavailable");return -1;}
  while(receipt||dirty){
   uint32_t ms=now();
   if(exiting){canvas_retain("Viewer: resident clock unavailable");return -1;}
   if((uint32_t)(ms-at)>5100u){canvas_retain("Viewer: resident presentation timeout");return -1;}
   rt->yield_ms(1);pump();if(retained)return -1;
  }
 }else if(receipt||dirty)return 0;
 uint32_t flags=0;
 if(!controls_requested&&!policy_requested){
  if(controller_active||contacts.contact_count||touch_count||buttons||blocked)return 0;
  uint32_t ms=now();if(exiting)return -1;
  if((uint32_t)(ms-resident_poll_at)<100u)return 0;
  resident_poll_at=ms;
  int32_t rc=resident_call(RISC_RESIDENT_CHECKPOINT_POLL,
   activity?RISC_RESIDENT_POLL_ACTIVITY:0,&flags);
  if(rc==RISC_RESIDENT_RETAINED)return -1;
  if(rc==RISC_RESIDENT_BUSY)return 0;
  if(rc!=RISC_RESIDENT_OK){exiting=true;return -1;}
  activity=false;policy_requested=(flags&RISC_RESIDENT_REPLY_POLICY_REQUEST)!=0;
  if(!policy_requested)return 0;
 }
 /* Close, rather than just quiesce, also works when the host's semantic scene
  * and this canvas share one provider. Exact model/navigation and last complete
  * logical pixels remain application-owned across the synchronous checkpoint. */
 uint32_t at=now();int32_t rc;
 if(exiting){canvas_retain("Viewer: resident clock unavailable");return -1;}
 do{
  rc=canvas->close(canvas->context,session);
  if(rc!=RISC_CANVAS_AGAIN&&rc!=RISC_CANVAS_BUSY)break;
  uint32_t ms=now();
  if(exiting){canvas_retain("Viewer: resident clock unavailable");return -1;}
  if((uint32_t)(ms-at)>5100u){canvas_retain("Viewer: resident canvas close timeout");return -1;}
  rt->yield_ms(1);
 }while(!retained);
 if(!result_ok(rc)){if(!retained)canvas_retain("Viewer: resident canvas close uncertain");return -1;}
 session=0;contacts=(risc_touch_snapshot_v1){0};touch_head=touch_count=0;
 buttons=nav_edges=0;blocked=true;last_sequence=0;
 uint32_t reason=controls_requested?RISC_RESIDENT_CHECKPOINT_CONTROLS:RISC_RESIDENT_CHECKPOINT_POLICY;
 rc=resident_call(reason,0,&flags);
 if(rc==RISC_RESIDENT_RETAINED)return -1;
 if(rc!=RISC_RESIDENT_OK&&rc!=RISC_RESIDENT_BUSY){exiting=true;return -1;}
 if(rc==RISC_RESIDENT_OK){
  if(reason==RISC_RESIDENT_CHECKPOINT_CONTROLS)controls_requested=false;
  else policy_requested=false;
 }
 risc_canvas_open_v1 request={sizeof(request),RISC_CANVAS_MONO1,RISC_CANVAS_RESPONSIVE,0,0};
 if(!result_ok(canvas->open(canvas->context,&request,&session))){exiting=true;return -1;}
 risc_canvas_geometry_v1 next={.struct_size=sizeof(next)};
 if(!result_ok(canvas->geometry(canvas->context,session,&next))||
    next.width!=width||next.height!=height){exiting=true;return -1;}
 geometry=next;
 /* Paper hosts may restore the exact settled image themselves. Only REDRAW
  * requires replay; CONFIGURATION_CHANGED alone is not pixel invalidation. */
 if(flags&RISC_RESIDENT_REPLY_REDRAW){dirty=true;pump();}
 return retained?-1:1;
}

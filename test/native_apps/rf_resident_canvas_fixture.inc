/* This substitutes only resident Runtime dispatch. It never claims to render
 * the real Home sheet or execute Xtensa instructions. The actual canvas owner
 * must release physical input/frame custody before this callback can run. */
static uint32_t rc_history_hash(void) {
 const unsigned char *bytes=(const unsigned char*)history;
 uint32_t value=2166136261u;
 for(size_t i=0;i<sizeof(history);i++)value=(value^bytes[i])*16777619u;
 return value;
}
static int32_t rc_checkpoint(uint64_t invocation,const risc_resident_request_v1 *q,risc_resident_reply_v1 *reply) {
 fx_io();assert(invocation==2&&q&&reply&&q->struct_size==sizeof(*q)&&reply->struct_size==sizeof(*reply));
 assert(rc_bind_calls==1&&!sc_retention_count);
 if(q->reason==RISC_RESIDENT_CHECKPOINT_POLL) {
  assert(!portable_radio_capture_active());rc_polls++;
  if(rc_policy)reply->flags=RISC_RESIDENT_REPLY_POLICY_REQUEST;
  return RISC_RESIDENT_OK;
 }
 assert(q->reason==RISC_RESIDENT_CHECKPOINT_CONTROLS||q->reason==RISC_RESIDENT_CHECKPOINT_POLICY);
 assert(!running&&!owned&&!capture_requested&&!fx_frames&&!fx_subs);
 assert(!sc_provider.claimed&&!sc_provider.subscription&&!sc_provider.touch&&!sc_provider.navigation);
 assert(!sc_provider.frames.lease&&!sc_provider.frames.receipts);
 assert(sc_provider.frames.session&&rf_bulk);
 if(q->reason==RISC_RESIDENT_CHECKPOINT_POLICY) {rc_policies++;rc_policy=false;return RISC_RESIDENT_OK;}
 rc_controls++;rc_saved=true;rc_saved_bulk=rf_bulk;
 rc_saved_history=history_count;rc_saved_next=history_next;
 rc_saved_view=view;rc_saved_page=page;rc_saved_hash=rc_history_hash();
 if(rc_busy){rc_busy--;return RISC_RESIDENT_BUSY;}
 return rc_reply;
}
static bool rc_get(risc_resident_client_v1 *out) {
 rc_bind_calls++;assert(out&&out->struct_size==sizeof(*out));
 if(rc_bind_mode==1){*out=(risc_resident_client_v1){0};return false;}
 if(rc_bind_mode==2){out->invocation=2;return false;}
 *out=(risc_resident_client_v1){.api_version=1,.struct_size=sizeof(*out),
  .invocation=2,.role=RISC_RESIDENT_ROLE_FOREGROUND,.checkpoint=rc_checkpoint};
 if(rc_bind_mode==3)out->role=RISC_RESIDENT_ROLE_HOST;
 return true;
}
static int rc_command(const char *op) {
 if(!strcmp(op,"rc_wait_retry")) {
  if(capture_retries!=1){assert(++rc_waits<256);return 2;}
  assert(capture_retry_delay==250&&portable_radio_capture_active());rc_waits=0;fx_checks++;return 1;
 }
 if(!strcmp(op,"rc_wait_recovered")) {
  if(capture_retries||!running||fx_rf_failure){assert(++rc_waits<512);return 2;}
  rc_waits=0;fx_checks++;return 1;
 }
 if(!strcmp(op,"rc_policy_on")){rc_policy=true;return 1;}
 if(!strcmp(op,"rc_preserved")) {
  assert(rc_saved&&rf_bulk==rc_saved_bulk&&history_count==rc_saved_history&&history_next==rc_saved_next);
  assert(view==rc_saved_view&&page==rc_saved_page&&rc_history_hash()==rc_saved_hash);
  assert(!running&&!owned&&!capture_requested&&!contact_down&&!contact_drag);
  assert(sc_provider.claimed==(sc_input_mode!=0));
  assert((sc_provider.touch!=NULL)==(sc_input_mode==2));
  fx_checks++;return 1;
 }
 if(!strcmp(op,"rc_receiver_status")) {
  assert(sc_badge_receiver_case&&sc_broadcast_probes&&!sc_broadcast_acquires&&!sc_broadcast_steps&&!sc_broadcast_pauses);
  bool unreadable=!strcmp(sc_badge_receiver_case,"unreadable-policy");
  const char *expected=unreadable?"RADIO POLICY UNAVAILABLE":"RF UNAVAILABLE / START RETRY";
  assert(sc_radio_control_calls==0&&sc_frames_checked&&!running&&!owned&&!started&&!capture_requested);
  assert(!waterfall_radio&&!radio_acquired&&capture_error&&message&&!strcmp(message,expected));
  assert(fx_radio_acquires==(unreadable?0u:1u)&&!fx_captures);
  fx_checks++;return 1;
 }
 return 0;
}

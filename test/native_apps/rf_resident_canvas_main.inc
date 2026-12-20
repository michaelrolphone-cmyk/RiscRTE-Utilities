int main(int argc,char **argv) {
 assert(argc==15);fx_directory=argv[1];fx_commands=fopen(argv[2],"r");assert(fx_commands);
 sc_w=(unsigned)atoi(argv[3]);sc_h=(unsigned)atoi(argv[4]);sc_format=(unsigned)atoi(argv[5]);
 sc_rotation=(unsigned)atoi(argv[6]);sc_touch_rotation=(unsigned)atoi(argv[7]);
 for(unsigned i=0;i<4;i++)sc_insets[i]=(unsigned)atoi(argv[8+i]);
 sc_input_mode=(unsigned)atoi(argv[12]);sc_brightness=(unsigned)atoi(argv[13]);
 bool admitted=atoi(argv[14])!=0;
 assert(sc_w<=FX_W&&sc_h<=FX_H&&sc_rotation<4&&sc_touch_rotation<4);
 memset(&fx_raster,0xa5,sizeof(fx_raster));fx_frame_delay=0;
 canvas_provider_init(&sc_provider,&fx_display_api,NULL,sc_rotation);
 sc_provider.touch_rotation=sc_touch_rotation;sc_canvas_api=sc_provider.api;sc_canvas_api.next=sc_next;
 sc_badge_receiver_case=getenv("RF_SHARED_BADGE_RECEIVER_CASE");
 sc_broadcast_fault=getenv("RF_SHARED_BROADCAST_FAULT");
 if(sc_badge_receiver_case)fx_no_radio=true;
 rc_bind_mode=getenv("RF_RESIDENT_BIND_MODE")?(unsigned)atoi(getenv("RF_RESIDENT_BIND_MODE")):0;
 rc_busy=getenv("RF_RESIDENT_BUSY")?(unsigned)atoi(getenv("RF_RESIDENT_BUSY")):0;
 rc_reply=getenv("RF_RESIDENT_REPLY")?atoi(getenv("RF_RESIDENT_REPLY")):RISC_RESIDENT_OK;
 fx_expected_launch=getenv("RF_RENDER_EXPECT_LAUNCH")?(unsigned)atoi(getenv("RF_RENDER_EXPECT_LAUNCH")):0;
 int initialized=app_module_init();
 if(sc_broadcast_fault) {
  const bool paused=!strcmp(sc_broadcast_fault,"pause-refused");
  assert(paused||!strcmp(sc_broadcast_fault,"acquire-denied"));
  assert(initialized<0&&sc_retention_count==1&&sc_broadcast_acquires==1&&!rc_bind_calls);
  assert(sc_broadcast_probes&&!sc_broadcast_steps&&!sc_frames_checked&&sc_broadcast_pauses==(unsigned)paused);
  assert((fx_grants!=0)==paused);assert(!fclose(fx_commands));
  printf("resident configured broadcast %s retained before frame\n",sc_broadcast_fault);return 0;
 }
 if(admitted) {
  assert(initialized==0);fx_app_api_phase=true;
  if(!rc_bind_mode)sc_corners();
  app_main();
  if(rc_bind_mode) {
   assert(rc_bind_calls==1&&!fx_captures&&!fx_done&&!rf_bulk&&!rc_controls&&!rc_polls);
  } else {
   assert(rc_bind_calls==1&&fx_checks&&sc_frames_checked);
   if(getenv("RF_RESIDENT_EXPECT_HOME"))assert(!fx_launches&&!fx_done&&!running&&!owned);
   else if(getenv("RF_RESIDENT_REPLY"))assert(rc_controls&&!running&&!owned);
   else assert(fx_done);
  }
 } else {
  if(initialized==0){app_main();assert(!fx_captures&&!fx_done);}
  assert(!fx_captures);
 }
 if(rc_bind_mode==2||rc_bind_mode==3||rc_reply==RISC_RESIDENT_DENIED||rc_reply==77) {
  assert(sc_retention_count==1); /* Runtime must keep this invocation; no fini. */
  assert(!fclose(fx_commands));puts("resident terminal custody preserved");return 0;
 }
 assert(!sc_retention_count);
 app_module_fini();assert(!sc_retention_count);
 assert(!fx_grants&&!fx_frames&&!fx_subs&&!sc_provider.frames.session&&!sc_provider.frames.receipts);
 assert(!sc_provider.frames.lease&&!sc_provider.frames.writable&&!sc_provider.frames.seeded.frame);
 assert(!sc_provider.companion_bound&&!sc_provider.subscription&&!sc_provider.claimed);
 assert(!sc_provider.touch&&!sc_provider.navigation&&!fx_sleeps);
 sc_guards();assert(!fclose(fx_commands));
 printf("resident-canvas admitted=%u checks=%u frames=%u gaps=%u geometry=%u controls=%u policies=%u launches=%u\n",
  admitted,fx_checks,sc_frames_checked,sc_gaps,sc_geometries,rc_controls,rc_policies,fx_launches);
 return 0;
}

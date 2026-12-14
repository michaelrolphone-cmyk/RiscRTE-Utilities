/* Actual Viewer + actual canvas provider, with a bounded resident Runtime
 * endpoint double. This verifies client boundaries, not host/hardware UI. */
static bool fx_resident_retention_case(void){
    return fx_is("resident-retained")||fx_is("resident-identity-lost")||
        fx_is("resident-bad-reply")||fx_is("resident-close-retained")||
        fx_is("resident-reopen-retained")||fx_is("resident-bad-client")||
        fx_is("resident-absent-dirty")||fx_is("resident-drain-clock-failed")||
        fx_is("resident-close-clock-failed");
}
static void fx_controls_event(void){
    FX_CHECK(fx_event_count<64);
    risc_touch_event_v1 e={.sequence=++fx_touch_state.sequence,
        .timestamp_ms=fx_ms,.kind=RISC_TOUCH_EVENT_BUTTON_DOWN,.id=0};
    fx_events[(fx_event_head+fx_event_count++)%64]=e;
}
static bool fx_gamepad_poll(void*c,size_t n){(void)c;FX_CHECK(!fx_retained&&n==4);return true;}
static bool fx_gamepad_snapshot(void*c,risc_usb_gamepad_state_v1*out,size_t*n){
    (void)c;FX_CHECK(!fx_retained&&*n);*n=1;
    *out=(risc_usb_gamepad_state_v1){.device=1,.connected=true,.hat=fx_gamepad_held?2:8};return true;
}
static const risc_usb_gamepad_api_v1 fx_gamepad_api={
    .api_version=1,.struct_size=sizeof(fx_gamepad_api),
    .poll=fx_gamepad_poll,.snapshot=fx_gamepad_snapshot};
static int32_t fx_canvas_open(void*c,const risc_canvas_open_v1*q,uint64_t*s){
    FX_CHECK(!fx_retained);fx_canvas_opens++;
    if(fx_canvas_opens>1&&fx_is("resident-reopen-failed"))return RISC_CANVAS_UNAVAILABLE;
    if(fx_canvas_opens>1&&fx_is("resident-reopen-retained")){
        fx_fault_seen=true;fx_provider.frames.retained=true;return RISC_CANVAS_RETAINED;
    }
    return canvas_provider_open(c,q,s);
}
static int32_t fx_canvas_close(void*c,uint64_t s){
    FX_CHECK(!fx_retained);fx_canvas_closes++;
    if(fx_is("resident-close-retry")&&fx_canvas_closes<3)return RISC_CANVAS_AGAIN;
    if(fx_is("resident-close-clock-failed")){fx_clock_failed=true;return RISC_CANVAS_AGAIN;}
    if(fx_is("resident-close-retained")){
        fx_fault_seen=true;fx_provider.frames.retained=true;return RISC_CANVAS_RETAINED;
    }
    return canvas_provider_close(c,s);
}
static int32_t fx_checkpoint(uint64_t invocation,const risc_resident_request_v1*q,risc_resident_reply_v1*r){
    FX_CHECK(!fx_retained&&invocation==7&&q->struct_size==sizeof(*q)&&!q->reserved);
    FX_CHECK(r->struct_size==sizeof(*r)&&!r->flags&&!fx_queue&&!fx_frame_state);
    FX_CHECK(!receipt&&!dirty&&!fx_provider.frames.lease&&!stream&&!source_stream&&!model_bytes);
    if(q->reason==RISC_RESIDENT_CHECKPOINT_POLL){
        fx_resident_polls++;FX_CHECK(session&&fx_provider.subscription&&fx_provider.claimed);
        FX_CHECK(!(q->flags&~RISC_RESIDENT_POLL_ACTIVITY));
        if(fx_is("resident-policy")){
            FX_CHECK(q->flags&RISC_RESIDENT_POLL_ACTIVITY);
            /* The old paper host uses CONFIGURATION_CHANGED as the optional
             * no-focus policy hint. Old clients may safely detach anyway. */
            r->flags=RISC_RESIDENT_REPLY_POLICY_REQUEST|RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED;
        }
        return RISC_RESIDENT_OK;
    }
    fx_resident_modals++;fx_resident_dispatching=true;
    FX_CHECK(!q->flags&&!session&&!fx_provider.frames.session);
    FX_CHECK(!fx_provider.subscription&&!fx_provider.claimed);
    FX_CHECK(fx_touch_subs==fx_touch_unsubs&&fx_foreground_claims==fx_foreground_releases);
    FX_CHECK(q->reason==(fx_is("resident-policy")?RISC_RESIDENT_CHECKPOINT_POLICY:RISC_RESIDENT_CHECKPOINT_CONTROLS));
    FX_CHECK(g_model.triangles&&g_model.triangle_count&&working&&snapshot);
    fx_resident_underlay_hash=fx_hash(fx_pixels,fx_pixels_size);
    if(fx_is("resident-busy")&&fx_resident_modals==1){fx_resident_dispatching=false;return RISC_RESIDENT_BUSY;}
    if(fx_is("resident-exit")){
        /* Actual paper controls can select Home/launch/sleep after drawing.
         * Runtime permits these flags on EXIT; clean return must not retain. */
        r->flags=RISC_RESIDENT_REPLY_REDRAW|RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED;
        fx_resident_dispatching=false;return RISC_RESIDENT_EXIT;
    }
    if(fx_is("resident-retained")){fx_fault_seen=true;return RISC_RESIDENT_RETAINED;}
    if(fx_is("resident-identity-lost")){fx_fault_seen=true;fx_retain();return RISC_RESIDENT_OK;}
    if(fx_is("resident-bad-reply")){fx_fault_seen=true;r->flags=UINT32_C(0x80000000);return RISC_RESIDENT_OK;}
    if(fx_is("resident-held-touch")){
        fx_event(RISC_TOUCH_EVENT_DOWN,9,width/2,height-16);
        fx_nav_buttons=RISC_NAV_CONFIRM;
    }
    if(fx_is("resident-held-gamepad"))fx_gamepad_held=true;
    r->flags=RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED;
    if(fx_format==RISC_DISPLAY_FORMAT_RGB565&&!fx_is("resident-config-only")){
        /* Simulate a completed host sheet. Child must reconstruct exactly
         * its previous logical image before ordinary Viewer presentation. */
        memset(fx_pixels,0x5a,fx_pixels_size);r->flags|=RISC_RESIDENT_REPLY_REDRAW;
    }
    fx_ms+=250;fx_resident_dispatching=false;return RISC_RESIDENT_OK;
}
static bool fx_resident_bind(risc_resident_client_v1*out){
    FX_CHECK(!fx_retained&&out->struct_size==sizeof(*out));
    if(strncmp(fx_case,"resident-",9)||fx_is("resident-ordinary"))return false;
    if(fx_is("resident-absent-dirty")){fx_fault_seen=true;out->invocation=7;return false;}
    *out=(risc_resident_client_v1){.api_version=1,.struct_size=sizeof(*out),
        .invocation=7,.role=RISC_RESIDENT_ROLE_FOREGROUND,.checkpoint=fx_checkpoint};
    if(fx_is("resident-bad-client")){fx_fault_seen=true;out->role=RISC_RESIDENT_ROLE_HOST;}
    return true;
}
static void fx_resident_test(void){
    FX_CHECK(risc_resident_app_descriptor_v1.api_version==1&&
        risc_resident_app_descriptor_v1.struct_size==sizeof(risc_resident_app_descriptor_v1_t)&&
        risc_resident_app_descriptor_v1.role==RISC_RESIDENT_ROLE_FOREGROUND&&
        !risc_resident_app_descriptor_v1.reserved);
    if(fx_is("resident-bad-client")||fx_is("resident-absent-dirty")){
        FX_CHECK(!canvas_open(CANVAS_VIEWER)&&!fx_canvas_opens&&!fx_cap_acquired);return;
    }
    fx_init_direct();FX_CHECK(mv_touch_begin());mv_controller_open(&g_controller,g_caps);
    g_view=(mv_view_t){0.7f,-0.9f,1.6f,12,-8};mv_touch_mode=2;mv_source=1;
    FX_CHECK(mv_render(false));fx_drain();
    mv_view_t saved_view=g_view;mv_model_t saved_model=g_model;
    uint32_t pixels=fx_hash(fx_pixels,fx_pixels_size),bitmap=fx_hash(snapshot,(size_t)stride*height);
    unsigned presents=fx_submits,opens=fx_canvas_opens;
    mv_contacts_t previous=fx_contact(width/2,height-16,7);
    mv_toolbar_capture=1;g_shade_capture=g_shade_tap=g_touch_was_down=true;
    g_last_tap_ms=40;g_motion=(mv_motion_t){.initialized=true,.pending_ms=800};
    t5_app_input_t input={0};
    if(fx_is("resident-policy")){activity=true;fx_ms+=100;}
    else{
        fx_controls_event();FX_CHECK(g_app->poll(&input,1));
        FX_CHECK(!fx_resident_modals);
    }
    if(fx_is("resident-ordinary")){
        FX_CHECK(input.exit_requested&&!resident_enabled&&!controls_requested);
        mv_controller_close(&g_controller);fx_direct_cleanup();return;
    }
    if(fx_is("resident-deferred")){
        size_t bytes=0;FX_CHECK(stream_open("builtin.obj",&bytes)&&bytes);
        FX_CHECK(canvas_checkpoint(false)==0&&!fx_resident_modals);stream_close(1);
        fx_clock_step=17;FX_CHECK(mv_render(true));fx_clock_step=0;
        FX_CHECK(!fx_resident_modals&&controls_requested);
        FX_CHECK(!fx_resident_modals&&receipt);
        pixels=fx_hash(fx_pixels,fx_pixels_size);
        bitmap=fx_hash(snapshot,(size_t)stride*height);presents=fx_submits;
    }
    if(fx_is("resident-motion")){
        /* Both an in-flight frame and a newer coalesced frame exist while
         * camera input remains held. The modal must drain without waiting
         * for a naturally idle gap between ordinary Viewer loop iterations. */
        g_controller.held=MV_PAD_RIGHT;g_view.yaw+=0.1f;FX_CHECK(mv_render(true));
        g_view.yaw+=0.1f;FX_CHECK(mv_render(true)&&receipt&&dirty);
        saved_view=g_view;bitmap=fx_hash(snapshot,(size_t)stride*height);
        presents=fx_submits+1;
    }
    if(fx_is("resident-drain-clock-failed")){
        FX_CHECK(mv_render(true)&&receipt);fx_clock_fail_at_yield=fx_yields+1;
    }
    bool alive=mv_resident_checkpoint(&input,&previous);
    if(fx_resident_retention_case()){
        FX_CHECK(!alive&&retained&&fx_retained);
        if(fx_is("resident-close-retained")||fx_is("resident-drain-clock-failed")||fx_is("resident-close-clock-failed"))FX_CHECK(!fx_resident_modals);
        else FX_CHECK(fx_resident_modals==1);
        return;
    }
    if(fx_is("resident-exit")||fx_is("resident-reopen-failed")){
        FX_CHECK(!alive&&!retained&&exiting&&!session);
        FX_CHECK(fx_canvas_opens==opens+(fx_is("resident-reopen-failed")?1u:0u));
        mv_controller_close(&g_controller);fx_direct_cleanup();return;
    }
    FX_CHECK(alive&&session&&fx_canvas_opens==opens+1&&fx_resident_modals==1);
    FX_CHECK(!memcmp(&g_view,&saved_view,sizeof(g_view))&&
        !memcmp(&g_model,&saved_model,sizeof(g_model))&&mv_touch_mode==2&&mv_source==1);
    FX_CHECK(!strcmp(g_path,"builtin.obj")&&fx_hash(snapshot,(size_t)stride*height)==bitmap);
    FX_CHECK(!previous.count&&!input.buttons&&!input.exit_requested&&!g_motion.initialized&&
        !g_touch_was_down&&!g_last_tap_ms&&!g_shade_capture&&!g_shade_tap&&mv_toolbar_capture==-1);
    if(fx_is("resident-busy")){
        FX_CHECK(controls_requested&&fx_submits==presents);
        FX_CHECK(mv_resident_checkpoint(&input,&previous)&&fx_resident_modals==2&&!controls_requested);
    }
    if(fx_is("resident-close-retry"))FX_CHECK(fx_canvas_closes==3);
    fx_drain();
    unsigned redraw=fx_format==RISC_DISPLAY_FORMAT_RGB565&&!fx_is("resident-config-only");
    FX_CHECK(fx_submits==presents+redraw&&fx_hash(fx_pixels,fx_pixels_size)==fx_resident_underlay_hash);
    if(!fx_is("resident-motion"))FX_CHECK(fx_resident_underlay_hash==pixels);
    if(fx_is("resident-held-touch")){
        FX_CHECK(g_app->poll(&input,1)&&blocked&&!input.buttons);
        mv_contacts_t current={0};bool home=false;FX_CHECK(!mv_touch_snapshot(&current,&home));
        fx_event(RISC_TOUCH_EVENT_UP,9,width/2,height-16);fx_nav_buttons=0;
        FX_CHECK(g_app->poll(&input,1)&&!blocked&&!input.buttons);
        FX_CHECK(mv_touch_snapshot(&current,&home)&&!current.count);
        FX_CHECK(!mv_handle_touch(&previous,&current,fx_ms)&&mv_touch_mode==2);
        fx_event(RISC_TOUCH_EVENT_DOWN,9,width/2,height-16);
        for(unsigned i=0;i<4&&!current.count;i++)FX_CHECK(g_app->poll(&input,1)&&mv_touch_snapshot(&current,&home));
        FX_CHECK(current.count==1);
        (void)mv_handle_touch(&previous,&current,fx_ms);previous=current;
        fx_event(RISC_TOUCH_EVENT_UP,9,width/2,height-16);
        for(unsigned i=0;i<4&&current.count;i++)FX_CHECK(g_app->poll(&input,1)&&mv_touch_snapshot(&current,&home));
        FX_CHECK(!current.count);
        FX_CHECK(mv_handle_touch(&previous,&current,fx_ms)&&mv_touch_mode==1);
    }
    if(fx_is("resident-held-gamepad")){
        FX_CHECK(fx_gamepad_held&&!g_controller.sources[0].armed);
        FX_CHECK(!mv_controller_poll(&g_controller));
        fx_gamepad_held=false;FX_CHECK(!mv_controller_poll(&g_controller)&&g_controller.sources[0].armed);
        fx_gamepad_held=true;FX_CHECK(mv_controller_poll(&g_controller)&MV_PAD_RIGHT);
        FX_CHECK(!memcmp(&g_view,&saved_view,sizeof(g_view)));
        fx_gamepad_held=false;
    }
    FX_CHECK(!policy_requested&&!controls_requested);
    mv_controller_close(&g_controller);fx_direct_cleanup();
}

/* Consume the provider's Controls intent once the current frame is settled.
 * The resident checkpoint owns presentation and return, never a local sheet. */
static void sdr_controls_dispatch(void) {
 if(!rf_canvas_controls_requested || failed || native_custody_retained ||
    surface.frame || paper_token || !display_settled || alarm_modal ||
    handoff_requested || !sdr_resident_active)return;
 resident_controls_requested=true;
 rf_canvas_controls_requested=false;
}

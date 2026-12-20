/* Bind once at app_main. A clean refusal does not authorize app-owned OS UI.
 * A malformed or identity-changing reply remains terminal custody. */
static bool sdr_resident_select(void) {
 if(native_custody_retained || !native_custody_runtime)return false;
 if(risc_runtime_get_api(1)!=native_custody_runtime) {
  portable_adapter_retain_silent();return false;
 }
 if(rt->struct_size<RISC_RUNTIME_RESIDENT_SHELL_V1_SIZE || !rt->resident_shell)
  return false;
 risc_resident_client_v1 next={.struct_size=sizeof(next)};
 bool got=rt->resident_shell(&next);
 if(native_custody_retained || risc_runtime_get_api(1)!=native_custody_runtime) {
  portable_adapter_retain_silent();return false;
 }
 if(!got) {
  /* The Runtime may leave the empty size-tagged request untouched or clear it.
   * Neither response permits a foreground fallback or any host callback. */
  if((next.struct_size!=0 && next.struct_size!=sizeof(next)) ||
     next.api_version || next.invocation || next.role || next.reserved ||
     next.register_shell || next.run_foreground || next.checkpoint ||
     next.request_foreground_exit || next.last_failure)
   portable_adapter_retain_silent();
  return false;
 }
 if(next.api_version!=RISC_RESIDENT_SHELL_API_V1 || next.struct_size<sizeof(next) ||
    !next.invocation || next.role!=RISC_RESIDENT_ROLE_FOREGROUND || next.reserved ||
    !next.checkpoint) {
  portable_adapter_retain_silent();return false;
 }
 resident=next;resident_ready=true;sdr_resident_active=true;return true;
}

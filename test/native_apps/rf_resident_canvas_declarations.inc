/* Explicit host Runtime dispatch model; canvas and RF controller are real. */
#include "RiscResidentShellV1.h"
static unsigned rc_polls,rc_policies,rc_controls,rc_bind_calls,rc_bind_mode;
static unsigned rc_busy,rc_saved_history,rc_saved_next,rc_saved_view,rc_saved_page;
static unsigned rc_waits;
static uint32_t rc_saved_hash;
static void *rc_saved_bulk;
static bool rc_policy,rc_saved;
static int rc_reply;
static int rc_command(const char *);
static bool rc_get(risc_resident_client_v1 *);

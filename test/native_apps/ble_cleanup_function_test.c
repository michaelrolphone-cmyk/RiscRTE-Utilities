/* Function-level host doubles: no adapter/provider ABI or hardware qualification.
 * The runner inserts current production code, never a copied cleanup algorithm. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <setjmp.h>
#include <string.h>

enum { BLE_STARTING, BLE_SCANNING, BLE_COMPLETE };
typedef struct { unsigned struct_size; bool restore_failed; } risc_ble_sensor_status_v1;
typedef struct { const void *api; } risc_runtime_capability_v1;
static struct { int phase; } scan;
static struct { bool retained; } name_client;
static risc_runtime_capability_v1 grant;
static uint64_t token;
static bool acquired, uncertain, dirty, restore_failed;
static const char *message;
static struct host_api {
    void *context;
    bool (*close)(void *, uint64_t);
    bool (*status)(void *, risc_ble_sensor_status_v1 *);
} provider, *host;
static struct runtime_api {
    bool (*release)(risc_runtime_capability_v1 *);
    void (*yield_ms)(uint32_t);
} runtime_value, *runtime = &runtime_value;
static int close_failures, grant_failures;
static unsigned closes, releases, waits, statuses;
static bool report_restore_failure;
static jmp_buf retained;

static bool fake_close(void *context, uint64_t id) {
    assert(context == &provider && id == 42 && token == 42);
    assert(acquired && grant.api == &provider && host == &provider);
    assert(releases == 0 && statuses == 0);
    closes++;
    return close_failures >= 0 && closes > (unsigned)close_failures;
}
static bool fake_status(void *context, risc_ble_sensor_status_v1 *state) {
    assert(context == &provider && state->struct_size == sizeof(*state));
    assert(token == 0 && !uncertain && acquired && releases == 0);
    assert(close_failures >= 0 && closes == (unsigned)close_failures + 1);
    statuses++;
    state->restore_failed = report_restore_failure;
    return true;
}
static bool fake_release(risc_runtime_capability_v1 *g) {
    assert(g == &grant && g->api == &provider && acquired);
    assert(token == 0 && host == &provider && statuses == 1);
    releases++;
    return grant_failures >= 0 && releases > (unsigned)grant_failures;
}
static void fake_yield(uint32_t ms) {
    assert(ms == 50 && uncertain && acquired && grant.api == &provider);
    assert(!dirty && scan.phase == BLE_SCANNING && message == NULL);
    waits++;
    if (waits == 12) {
        assert(close_failures == -1 || grant_failures == -1);
        longjmp(retained, 1); /* Test escape only; production remains retained. */
    }
    assert(waits < 12);
}

/* PRODUCTION_CLEANUP */

static void reset(void) {
    provider = (struct host_api){ &provider, fake_close, fake_status };
    runtime_value = (struct runtime_api){ fake_release, fake_yield };
    host = &provider;
    grant.api = &provider;
    token = 42;
    acquired = true;
    uncertain = dirty = restore_failed = name_client.retained = false;
    report_restore_failure = false;
    scan.phase = BLE_SCANNING;
    message = NULL;
    closes = releases = waits = statuses = 0;
    close_failures = grant_failures = 0;
}
static void run_fault(int kind, int failures) {
    reset();
    if (kind == 0) close_failures = failures;
    else grant_failures = failures;
    if (setjmp(retained)) {
        assert(failures == -1 && uncertain && acquired && host == &provider);
        assert(grant.api == &provider && !dirty && waits == 12);
        if (kind == 0) assert(token == 42 && closes == 12 && releases == 0 && statuses == 0);
        else assert(token == 0 && closes == 1 && releases == 12 && statuses == 1);
    } else {
        assert(portable_radio_suspend());
        assert(failures >= 0);
        assert(!uncertain && !acquired && token == 0 && host == NULL && grant.api == NULL);
        assert(dirty && scan.phase == BLE_COMPLETE && statuses == 1);
        assert(waits == (unsigned)failures);
        assert(closes == (unsigned)(kind == 0 ? failures : 0) + 1);
        assert(releases == (unsigned)(kind == 1 ? failures : 0) + 1);
        assert(!strcmp(message, "Paused - tap Scan"));
    }
    printf("%s refusals=%d PASS\n", kind == 0 ? "close" : "grant", failures);
}
int main(void) {
    const int failures[] = {0, 1, 3, -1};
    for (int kind = 0; kind < 2; kind++)
        for (unsigned i = 0; i < 4; i++) run_fault(kind, failures[i]);
    reset(); uncertain = true;
    assert(!portable_radio_suspend());
    assert(closes == 0 && releases == 0 && waits == 0 && statuses == 0 && token == 42 && acquired);
    puts("uncertain-entry PASS");
    reset(); name_client.retained = true;
    assert(!portable_radio_suspend());
    assert(closes == 0 && releases == 0 && waits == 0 && statuses == 0 && token == 42 && acquired);
    puts("retained-name-entry PASS");
    reset(); report_restore_failure = true;
    assert(portable_radio_suspend() && restore_failed);
    assert(!strcmp(message, "Bluetooth restore failed"));
    puts("restore-failure PASS");
    puts("11 cleanup function cases passed; no full-app or hardware qualification");
    return 0;
}

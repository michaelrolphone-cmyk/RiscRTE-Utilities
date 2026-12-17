/* Compile the selected owning-source provider unchanged. The runner supplies
 * -I <System>/Services; compiler dependency receipts pin its complete closure.
 * These extra symbols only inspect the actual hit map and rendered document. */
#include "scene_witness.h"
#include "scene_host/host.c"
#include <assert.h>

bool calculator_parity_hit_bounds(uint32_t node, calculator_parity_rect *out) {
    assert(out && active && view_current());
    for (unsigned i = 0; i < visible.count; ++i) {
        const hit *h = &visible.items[i];
        if (h->node == node && h->kind == HIT_ACTION) {
            *out = (calculator_parity_rect){h->x, h->y, h->w, h->h};
            return true;
        }
    }
    return false;
}

static uint64_t calculator_parity_hash(uint64_t value, uint32_t field) {
    for (unsigned i = 0; i < 4; ++i) {
        value = (value ^ (field & 255u)) * UINT64_C(1099511628211);
        field >>= 8;
    }
    return value;
}

void calculator_parity_observe(uint64_t expected_session,
                              const risc_components_document_v1 *expected_document,
                              calculator_parity_view *out) {
    assert(out && active && session == expected_session && view_current());
    assert(!pending && !dirty && !rasterizing && !closing && !paused && !pausing);
    assert(!contact && !raw_count && !have_event && !key_count && !navigation_buttons);
    assert(model == &logical_model && model->components);
    assert(!memcmp(&document, expected_document, sizeof(document)));
    assert(!memcmp(&frame_model.doc, expected_document, sizeof(document)));
    uint64_t signature = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < visible.count; ++i) {
        const hit *h = &visible.items[i];
        assert(h->x >= 0 && h->y >= 0 && h->w > 0 && h->h > 0);
        assert((unsigned)(h->x + h->w) <= width && (unsigned)(h->y + h->h) <= height);
        const uint32_t fields[] = {(uint32_t)h->x, (uint32_t)h->y,
            (uint32_t)h->w, (uint32_t)h->h, h->kind, h->node, h->target, (uint32_t)h->value};
        for (unsigned j = 0; j < sizeof(fields) / sizeof(fields[0]); ++j)
            signature = calculator_parity_hash(signature, fields[j]);
    }
    *out = (calculator_parity_view){
        .width = info.width, .height = info.height, .revision = document.revision,
        .hits = visible.count, .layout_signature = signature, .last_event = queued,
        .rendered_navigation_matches =
            !memcmp(&frame_model.navigation_path, &logical_model.navigation_path,
                    sizeof(logical_model.navigation_path)) &&
            frame_model.focus_index == logical_model.focus_index
    };
    /* open_document resets the event counter; queued retains old backing
     * bytes until a new emit. Do not represent those bytes as a new event. */
    if (!event_serial) out->last_event = (risc_scene_event_v1){0};
}

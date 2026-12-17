#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "RiscSceneKeypadV1.h"

typedef struct { int x, y, w, h; } calculator_parity_rect;
typedef struct {
    unsigned width, height, revision, hits;
    uint64_t layout_signature;
    risc_scene_event_v1 last_event;
    bool rendered_navigation_matches;
} calculator_parity_view;

/* Read-only witnesses of the selected production presenter. They never set
 * geometry, manufacture events, mutate model state or implement hit testing. */
bool calculator_parity_hit_bounds(uint32_t node, calculator_parity_rect *out);
void calculator_parity_observe(uint64_t expected_session,
                              const risc_components_document_v1 *expected_document,
                              calculator_parity_view *out);

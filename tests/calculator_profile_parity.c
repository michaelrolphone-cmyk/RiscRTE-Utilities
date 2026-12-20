/* Host integration witness. The application, semantic scene host, modality
 * profiles, layout, hit testing, input arbitration and rasterizer are production
 * sources. Only the Runtime grant/resident boundary and physical devices below
 * are doubled. No Calculator action is injected at the semantic event boundary.
 *
 * A scene reads display geometry when it opens. A layout refresh therefore uses
 * the application's real resident POLICY handoff: snapshot/close, change the
 * display boundary, reopen the same document/navigation, then restore. One
 * refresh is that complete changed-and-restored pair, as in the recovered test.
 */
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CALCULATOR_SCENE_SOURCE
#define CALCULATOR_SCENE_SOURCE "../Apps/calculator_scene.c"
#endif
#include CALCULATOR_SCENE_SOURCE
#include "RiscDisplayOutputV1.h"
#include "RiscInputNavigationV1.h"
#include "RiscPlatformClockV1.h"
#include "RiscProviderV2.h"
#include "RiscTouchV1.h"
#include "SceneProfileV1.h"
#include "../test/shared_calculator/profile_parity/scene_witness.h"

extern const risc_driver_v2 *calculator_color_profile_get(uint32_t);
extern const risc_driver_v2 *calculator_paper_profile_get(uint32_t);

static const risc_driver_v2 *fixture_host, *fixture_profile;
static unsigned fixture_width, fixture_height, fixture_original_width;
static unsigned fixture_original_height, fixture_format;
static bool fixture_buttons;
static const char *fixture_sequence, *fixture_expected;
static calculator fixture_oracle, fixture_saved_state;
static risc_components_document_v1 fixture_saved_document;
static risc_scene_navigation_v1 fixture_saved_navigation;
static calculator_parity_view fixture_saved_view;
static uint64_t fixture_saved_session, fixture_changed_session;
static unsigned fixture_saved_frames, fixture_changed_frames;
static unsigned fixture_saved_info_calls;
static uint64_t fixture_before_event;
static uint32_t fixture_target_node, fixture_target_action;
static unsigned fixture_position, fixture_actions, fixture_refreshes;
static unsigned fixture_policy_requests, fixture_policy_dispatches;
static unsigned fixture_cancelled_gestures, fixture_navigation_steps;
static unsigned fixture_deferred_focus_renders;
static unsigned fixture_grants, fixture_releases, fixture_retains, fixture_yields;
static unsigned fixture_checkpoints;
static uint64_t fixture_ms;

enum fixture_phase {
    FIXTURE_CANCEL_BEGIN, FIXTURE_CANCEL_WAIT, FIXTURE_SELECT,
    FIXTURE_WAIT_KEY, FIXTURE_RESIZE_ARMED, FIXTURE_RESIZED,
    FIXTURE_RESTORE_ARMED, FIXTURE_RESTORED, FIXTURE_FINISHED
};
static enum fixture_phase fixture_phase;

/* The largest fixture is 480x800 (also exercised at 800x480). The guard bytes
 * are checked on every release/submit/completion, including under sanitizers. */
static uint8_t fixture_pixels[800u * 800u * 2u + 32u];
static bool fixture_surface_held, fixture_presenting;
static unsigned fixture_frames, fixture_completed_frames, fixture_acquires;
static unsigned fixture_surface_releases, fixture_rasterized_frames;
static unsigned fixture_status_polls, fixture_info_calls;
static uint64_t fixture_pixel_bytes, fixture_frame_id;
static size_t fixture_surface_bytes;
static bool fixture_subscribed, fixture_nav_claimed;
static unsigned fixture_subscriptions, fixture_unsubscriptions;
static risc_touch_event_v1 fixture_touch_events[4];
static unsigned fixture_touch_count, fixture_touch_at, fixture_touch_edges;
static uint64_t fixture_touch_sequence;
static uint32_t fixture_nav_press, fixture_nav_buttons;
static unsigned fixture_nav_hold, fixture_held_frames, fixture_confirm_presses;

static void fixture_same(const calculator *a, const calculator *b) {
    assert(a->value == b->value && a->accumulator == b->accumulator);
    assert(a->repeat_value == b->repeat_value && !strcmp(a->text, b->text));
    assert(a->pending == b->pending && a->repeat == b->repeat);
    assert(a->editing == b->editing && a->waiting == b->waiting);
    assert(a->error == b->error);
}

static void fixture_guards(void) {
    assert(fixture_surface_bytes + 32 <= sizeof(fixture_pixels));
    for (unsigned i = 0; i < 16; ++i) {
        assert(fixture_pixels[i] == 0xa5);
        assert(fixture_pixels[16 + fixture_surface_bytes + i] == 0xa5);
    }
}

static bool fixture_get_info(void *context, risc_display_info_v1 *out) {
    (void)context;
    ++fixture_info_calls;
    *out = (risc_display_info_v1){
        .api_version = 1, .struct_size = sizeof(*out),
        .width = fixture_width, .height = fixture_height,
        .supported_formats = RISC_DISPLAY_FORMAT_BIT(fixture_format),
        .preferred_format = fixture_format
    };
    return true;
}

static bool fixture_acquire_surface(void *context, uint32_t format,
                                    risc_display_surface_v1 *out) {
    (void)context;
    assert(format == fixture_format);
    assert(!fixture_surface_held && !fixture_presenting);
    unsigned stride = format == RISC_DISPLAY_FORMAT_MONO1
                    ? (fixture_width + 7) / 8 : fixture_width * 2;
    fixture_surface_bytes = (size_t)stride * fixture_height;
    assert(fixture_surface_bytes + 32 <= sizeof(fixture_pixels));
    memset(fixture_pixels, 0xa5, fixture_surface_bytes + 32);
    fixture_surface_held = true;
    ++fixture_acquires;
    *out = (risc_display_surface_v1){
        ++fixture_frame_id, fixture_pixels + 16, fixture_width, fixture_height,
        stride, (uint32_t)fixture_surface_bytes, format
    };
    return true;
}

static void fixture_release_surface(void *context, uint64_t frame) {
    (void)context;
    assert(frame == fixture_frame_id && fixture_surface_held);
    assert(!fixture_presenting);
    fixture_guards();
    fixture_surface_held = false;
    ++fixture_surface_releases;
}

static bool fixture_submit_surface(void *context, uint64_t frame,
                                   const risc_display_rect_v1 *damage, size_t count,
                                   const risc_display_present_options_v1 *options,
                                   uint64_t *token) {
    (void)context; (void)damage;
    assert(fixture_surface_held && !fixture_presenting);
    assert(frame == fixture_frame_id && count == 0);
    assert(options->queue_policy == RISC_DISPLAY_QUEUE_FIFO);
    assert(options->intent == RISC_DISPLAY_PRESENT_LOW_LATENCY);
    fixture_guards();
    /* A draw sink cannot satisfy this: the real raster must write nonuniform
     * pixels (text and key controls) inside the guarded physical surface. */
    bool varied = false, written = false;
    if (fixture_format == RISC_DISPLAY_FORMAT_RGB565) {
        /* Compare complete pixels: a solid 0x0841 surface has varying bytes
         * but only one pixel value, and must not satisfy the raster witness. */
        for (size_t i = 0; i < fixture_surface_bytes; i += 2) {
            if (memcmp(fixture_pixels + 16 + i, fixture_pixels + 16, 2)) varied = true;
            if (fixture_pixels[16 + i] != 0xa5 || fixture_pixels[17 + i] != 0xa5) written = true;
            if (varied && written) break;
        }
    } else {
        bool black = false, white = false;
        for (size_t i = 0; i < fixture_surface_bytes; ++i) {
            uint8_t byte = fixture_pixels[16 + i];
            black |= byte != 0; white |= byte != 0xff; written |= byte != 0xa5;
            if (black && white && written) { varied = true; break; }
        }
    }
    assert(varied && written);
    ++fixture_rasterized_frames;
    fixture_pixel_bytes += fixture_surface_bytes;
    fixture_surface_held = false;
    fixture_presenting = true;
    fixture_status_polls = 0;
    *token = ++fixture_frames;
    return true;
}

static bool fixture_present_status(void *context, uint64_t token,
                                   risc_display_present_status_v1 *out) {
    (void)context;
    assert(!fixture_surface_held && fixture_presenting && token == fixture_frames);
    fixture_guards();
    out->state = ++fixture_status_polls < 2
               ? RISC_DISPLAY_PRESENT_ACTIVE : RISC_DISPLAY_PRESENT_COMPLETE;
    if (out->state == RISC_DISPLAY_PRESENT_COMPLETE) {
        fixture_presenting = false;
        ++fixture_completed_frames;
    }
    return true;
}

static uint64_t fixture_touch_subscribe(void *context) {
    (void)context;
    assert(!fixture_subscribed && fixture_touch_at == fixture_touch_count);
    fixture_subscribed = true;
    return ++fixture_subscriptions;
}

static bool fixture_touch_unsubscribe(void *context, uint64_t subscription) {
    (void)context;
    assert(fixture_subscribed && subscription == fixture_subscriptions);
    assert(fixture_touch_at == fixture_touch_count);
    fixture_subscribed = false;
    ++fixture_unsubscriptions;
    return true;
}

static bool fixture_touch_poll(void *context, size_t maximum) {
    (void)context;
    assert(maximum <= 2);
    return true;
}

static int32_t fixture_touch_next(void *context, uint64_t subscription,
                                 risc_touch_event_v1 *out) {
    (void)context;
    assert(fixture_subscribed && subscription == fixture_subscriptions);
    if (fixture_touch_at == fixture_touch_count) return 0;
    *out = fixture_touch_events[fixture_touch_at++];
    ++fixture_touch_edges;
    return 1;
}

static bool fixture_touch_snapshot(void *context, risc_touch_snapshot_v1 *out) {
    (void)context;
    /* Queued complete reports end in UP. The provider still receives every
     * DOWN/MOVE/UP edge through next(), with its authoritative final snapshot. */
    *out = (risc_touch_snapshot_v1){
        .sequence = fixture_touch_sequence, .timestamp_ms = fixture_ms,
        .width = (uint16_t)fixture_width, .height = (uint16_t)fixture_height
    };
    return true;
}

static bool fixture_navigation_poll(void *context, risc_input_navigation_frame_v1 *out) {
    (void)context;
    *out = (risc_input_navigation_frame_v1){0};
    if (fixture_nav_press) {
        out->buttons = out->pressed = fixture_nav_press;
        fixture_nav_buttons = fixture_nav_press;
        fixture_nav_press = 0;
    } else if (fixture_nav_hold) {
        --fixture_nav_hold;
        out->buttons = fixture_nav_buttons;
        assert(fixture_nav_buttons == RISC_NAV_CONFIRM);
        ++fixture_held_frames;
    } else if (fixture_nav_buttons) {
        out->released = fixture_nav_buttons;
        fixture_nav_buttons = 0;
    }
    return true;
}

static bool fixture_foreground(void *context, const risc_input_foreground_v1 *claims,
                                size_t count) {
    (void)context;
    assert(count <= 1);
    if (count) {
        assert(!fixture_nav_claimed && !strcmp(claims[0].capability, "input.touch.raw"));
        assert(claims[0].api_version == 1);
        fixture_nav_claimed = true;
    } else {
        assert(fixture_nav_claimed);
        fixture_nav_claimed = false;
    }
    return true;
}

static bool fixture_navigation_reset(void *context) {
    (void)context;
    assert(!fixture_nav_press && !fixture_nav_buttons && !fixture_nav_hold);
    return true;
}

static uint64_t fixture_now(void *context) { (void)context; return fixture_ms; }
static void fixture_sleep(void *context, uint32_t ms) {
    (void)context; (void)ms;
    assert(!"scene provider must cooperate without sleeping");
}

static const risc_display_output_api_v1 fixture_display = {
    1, sizeof(fixture_display), NULL, fixture_get_info, fixture_acquire_surface,
    fixture_release_surface, fixture_submit_surface, fixture_present_status, NULL, NULL
};
static const risc_touch_api_v1 fixture_touch = {
    1, sizeof(fixture_touch), NULL, fixture_touch_subscribe, fixture_touch_unsubscribe,
    fixture_touch_poll, fixture_touch_next, fixture_touch_snapshot
};
static const risc_input_navigation_api_v1 fixture_navigation = {
    1, sizeof(fixture_navigation), NULL, fixture_navigation_poll,
    fixture_foreground, fixture_navigation_reset
};
static const risc_platform_clock_api_v1 fixture_clock = {
    1, sizeof(fixture_clock), NULL, fixture_now, fixture_sleep
};

static void fixture_queue_navigation(uint32_t button, unsigned held) {
    assert(!fixture_nav_press && !fixture_nav_buttons && !fixture_nav_hold);
    fixture_nav_press = button;
    fixture_nav_hold = held;
    if (button == RISC_NAV_CONFIRM) ++fixture_confirm_presses;
}

static void fixture_queue_touch(uint32_t node, bool cancel) {
    calculator_parity_rect bounds;
    assert(calculator_parity_hit_bounds(node, &bounds));
    assert(bounds.x >= 0 && bounds.y >= 0 && bounds.w > 0 && bounds.h > 0);
    int x = bounds.x + bounds.w / 2, y = bounds.y + bounds.h / 2;
    assert((unsigned)x < fixture_width && (unsigned)y < fixture_height);
    assert(fixture_touch_at == fixture_touch_count);
    fixture_touch_at = fixture_touch_count = 0;
    fixture_touch_events[fixture_touch_count++] = (risc_touch_event_v1){
        ++fixture_touch_sequence, fixture_ms, RISC_TOUCH_EVENT_DOWN, 0,
        (uint16_t)x, (uint16_t)y
    };
    if (cancel) {
        /* Move left off the first-column key. This exceeds touch slop without
         * invoking the provider's right-swipe Back or vertical scroll gesture. */
        assert(x > (int)(fixture_width / 24) + 1);
        x = 1;
        fixture_touch_events[fixture_touch_count++] = (risc_touch_event_v1){
            ++fixture_touch_sequence, fixture_ms + 10, RISC_TOUCH_EVENT_MOVE, 0,
            (uint16_t)x, (uint16_t)y
        };
    }
    fixture_touch_events[fixture_touch_count++] = (risc_touch_event_v1){
        ++fixture_touch_sequence, fixture_ms + 20, RISC_TOUCH_EVENT_UP, 0,
        (uint16_t)x, (uint16_t)y
    };
    fixture_ms += 20;
}

static const risc_scene_node_v1 *fixture_key_node(char key) {
    /* Resolve what the user sees, independently of the application's keys[].
     * Searching keys[] here would silently compensate for a broken key mapping. */
    char literal[] = {key, 0};
    const char *label = key == '*' ? "x" : key == 'S' ? "+/-"
                      : key == 'B' ? "DEL" : literal;
    const risc_scene_node_v1 *found = NULL;
    for (unsigned i = 0; i < document.node_count; ++i)
        if (document.nodes[i].kind == RISC_COMPONENT_KEY &&
            !strcmp(document.nodes[i].label, label)) {
            assert(!found);
            found = &document.nodes[i];
        }
    assert(found && found->action && found->id);
    return found;
}

static void fixture_display_matches_model(void) {
    const char *expected = state.error == CALC_DIV_ZERO ? "DIV BY ZERO"
                         : state.error == CALC_OVERFLOW ? "OVERFLOW" : state.text;
    assert(document.node_count == 21 && !strcmp(document.nodes[0].label, expected));
    char hint[40];
    if (state.error) snprintf(hint, sizeof(hint), "C OR DIGIT TO RESET");
    else if (state.pending) snprintf(hint, sizeof(hint), "6 DP %c", state.pending);
    else snprintf(hint, sizeof(hint), "6 DP");
    assert(!strcmp(document.nodes[0].text, hint));
}

static void fixture_observe(calculator_parity_view *view, risc_scene_navigation_v1 *nav) {
    uint32_t flags = 0;
    *nav = (risc_scene_navigation_v1){.struct_size = sizeof(*nav)};
    assert(scene->snapshot(scene->context, session, nav, &flags) == RISC_SCENE_OK);
    assert(!(flags & (RISC_SCENE_PRESENTING | RISC_SCENE_INPUT_BUSY | RISC_SCENE_CLOSING)));
    calculator_parity_observe(session, &document, view);
    assert(view->width == fixture_width && view->height == fixture_height);
    assert(view->revision == document.revision && view->hits >= 19);
    fixture_display_matches_model();
}

static void fixture_preserved(const risc_scene_navigation_v1 *nav) {
    fixture_same(&state, &fixture_saved_state);
    assert(!memcmp(&document, &fixture_saved_document, sizeof(document)));
    assert(!memcmp(nav, &fixture_saved_navigation, sizeof(*nav)));
    assert(!last_event); /* A reopened provider has a fresh event sequence. */
}

static void fixture_request_policy(risc_resident_reply_v1 *reply,
                                   enum fixture_phase next_phase) {
    fixture_phase = next_phase;
    reply->flags = RISC_RESIDENT_REPLY_POLICY_REQUEST;
    ++fixture_policy_requests;
}

static int32_t fixture_checkpoint(uint64_t invocation,
                                  const risc_resident_request_v1 *request,
                                  risc_resident_reply_v1 *reply) {
    assert(invocation == 42 && request->struct_size == sizeof(*request));
    assert(reply->struct_size == sizeof(*reply) && !request->reserved);
    assert(!fixture_surface_held && !fixture_presenting);
    assert(!fixture_nav_press && !fixture_nav_buttons && !fixture_nav_hold);
    assert(fixture_touch_at == fixture_touch_count);
    assert(++fixture_checkpoints < 10000);
    if (request->reason == RISC_RESIDENT_CHECKPOINT_POLICY) {
        assert(!request->flags && !session && !fixture_subscribed && !fixture_nav_claimed);
        assert(fixture_host->quiesce());
        fixture_same(&state, &fixture_saved_state);
        assert(!memcmp(&document, &fixture_saved_document, sizeof(document)));
        assert(!memcmp(&navigation, &fixture_saved_navigation, sizeof(navigation)));
        if (fixture_phase == FIXTURE_RESIZE_ARMED) {
            fixture_width = fixture_original_height;
            fixture_height = fixture_original_width == fixture_original_height
                           ? fixture_original_width + 80 : fixture_original_width;
            fixture_phase = FIXTURE_RESIZED;
        } else {
            assert(fixture_phase == FIXTURE_RESTORE_ARMED);
            fixture_width = fixture_original_width;
            fixture_height = fixture_original_height;
            fixture_phase = FIXTURE_RESTORED;
        }
        reply->flags = RISC_RESIDENT_REPLY_REDRAW | RISC_RESIDENT_REPLY_CONFIGURATION_CHANGED;
        ++fixture_policy_dispatches;
        return RISC_RESIDENT_OK;
    }
    assert(request->reason == RISC_RESIDENT_CHECKPOINT_POLL);
    calculator_parity_view view;
    risc_scene_navigation_v1 nav;
    fixture_observe(&view, &nav);

    if (fixture_phase == FIXTURE_WAIT_KEY) {
        assert(last_event == fixture_before_event + 1);
        assert(view.last_event.sequence == last_event);
        assert(view.last_event.kind == RISC_SCENE_ACTION_EVENT);
        assert(view.last_event.node == fixture_target_node);
        assert(view.last_event.action == fixture_target_action);
        assert(nav.focus[nav.depth - 1] == fixture_target_node);
        /* Existing presenter behavior: touching a key whose display document
         * does not change can move logical focus without scheduling a raster.
         * Report that host observation explicitly. Both mandatory refresh
         * phases below must paint the preserved focus into a completed frame. */
        if (!view.rendered_navigation_matches) ++fixture_deferred_focus_renders;
        calc_key(&fixture_oracle, fixture_sequence[fixture_position]);
        fixture_same(&fixture_oracle, &state);
        ++fixture_actions;
        fixture_saved_state = state;
        fixture_saved_document = document;
        fixture_saved_navigation = nav;
        fixture_saved_view = view;
        fixture_saved_session = session;
        fixture_saved_frames = fixture_completed_frames;
        fixture_saved_info_calls = fixture_info_calls;
        fixture_request_policy(reply, FIXTURE_RESIZE_ARMED);
        return RISC_RESIDENT_OK;
    }
    fixture_same(&fixture_oracle, &state);
    if (fixture_phase == FIXTURE_RESIZED) {
        fixture_preserved(&nav);
        assert(view.rendered_navigation_matches);
        assert(session != fixture_saved_session);
        assert(view.layout_signature != fixture_saved_view.layout_signature);
        assert(fixture_info_calls == fixture_saved_info_calls + 1);
        assert(fixture_completed_frames > fixture_saved_frames);
        fixture_changed_frames = fixture_completed_frames;
        fixture_changed_session = session;
        fixture_request_policy(reply, FIXTURE_RESTORE_ARMED);
        return RISC_RESIDENT_OK;
    }
    if (fixture_phase == FIXTURE_RESTORED) {
        fixture_preserved(&nav);
        assert(view.rendered_navigation_matches);
        assert(session != fixture_saved_session && session != fixture_changed_session);
        assert(view.layout_signature == fixture_saved_view.layout_signature);
        assert(fixture_info_calls == fixture_saved_info_calls + 2);
        assert(fixture_completed_frames > fixture_changed_frames);
        assert(fixture_width == fixture_original_width && fixture_height == fixture_original_height);
        ++fixture_refreshes;
        ++fixture_position;
        fixture_navigation_steps = 0;
        fixture_phase = FIXTURE_SELECT;
    }
    if (fixture_phase == FIXTURE_CANCEL_BEGIN) {
        fixture_before_event = last_event;
        fixture_queue_touch(fixture_key_node('7')->id, true);
        fixture_phase = FIXTURE_CANCEL_WAIT;
        return RISC_RESIDENT_OK;
    }
    if (fixture_phase == FIXTURE_CANCEL_WAIT) {
        assert(last_event == fixture_before_event && !view.last_event.sequence);
        ++fixture_cancelled_gestures;
        fixture_phase = FIXTURE_SELECT;
    }
    assert(fixture_phase == FIXTURE_SELECT);
    if (!fixture_sequence[fixture_position]) {
        fixture_phase = FIXTURE_FINISHED;
        return RISC_RESIDENT_EXIT;
    }
    const risc_scene_node_v1 *node = fixture_key_node(fixture_sequence[fixture_position]);
    fixture_target_node = node->id;
    fixture_target_action = node->action;
    if (fixture_buttons && nav.focus[nav.depth - 1] != node->id) {
        assert(++fixture_navigation_steps <= document.node_count);
        fixture_queue_navigation(RISC_NAV_DOWN, 0);
        return RISC_RESIDENT_OK;
    }
    fixture_before_event = last_event;
    if (fixture_buttons) fixture_queue_navigation(RISC_NAV_CONFIRM, 2);
    else fixture_queue_touch(node->id, false);
    fixture_phase = FIXTURE_WAIT_KEY;
    return RISC_RESIDENT_OK;
}

static bool fixture_acquire(const char *capability, uint32_t version, uint64_t instance,
                            risc_runtime_capability_v1 *out) {
    assert(!strcmp(capability, RISC_SCENE_CAPABILITY) && version == 1 && !instance);
    assert(out->struct_size == sizeof(*out) && fixture_grants++ == 0);
    out->api = fixture_host->capability;
    return true;
}

static bool fixture_release(risc_runtime_capability_v1 *out) {
    assert(out->api == fixture_host->capability && fixture_releases++ == 0);
    assert(fixture_host->quiesce());
    return true;
}

static bool fixture_retain(void) { ++fixture_retains; return true; }
static void fixture_yield(uint32_t ms) {
    assert(ms == 20 && ++fixture_yields < 1000000);
    fixture_ms += ms;
}
static bool fixture_resident(risc_resident_client_v1 *out) {
    *out = (risc_resident_client_v1){
        .api_version = 1, .struct_size = sizeof(*out), .invocation = 42,
        .role = RISC_RESIDENT_ROLE_FOREGROUND, .checkpoint = fixture_checkpoint
    };
    return true;
}
static const risc_runtime_api_v1 fixture_runtime = {
    .api_version = 1, .struct_size = sizeof(fixture_runtime),
    .acquire = fixture_acquire, .release = fixture_release,
    .retain_invocation = fixture_retain, .yield_ms = fixture_yield,
    .resident_shell = fixture_resident
};
const risc_runtime_api_v1 *risc_runtime_get_api(uint32_t version) {
    return version == 1 ? &fixture_runtime : NULL;
}

int main(int argc, char **argv) {
    assert(argc == 7);
    fixture_width = fixture_original_width = (unsigned)atoi(argv[1]);
    fixture_height = fixture_original_height = (unsigned)atoi(argv[2]);
    assert(fixture_width >= 200 && fixture_width <= 800);
    assert(fixture_height >= 240 && fixture_height <= 800);
    bool paper = atoi(argv[3]) != 0;
    fixture_buttons = atoi(argv[4]) != 0;
    fixture_sequence = argv[5]; fixture_expected = argv[6];
    assert(*fixture_sequence && strlen(fixture_sequence) < 128);
    fixture_format = paper ? RISC_DISPLAY_FORMAT_MONO1 : RISC_DISPLAY_FORMAT_RGB565;
    fixture_profile = paper ? calculator_paper_profile_get(2) : calculator_color_profile_get(2);
    fixture_host = t5_driver_get(2);
    assert(fixture_profile && fixture_host && fixture_profile->start(NULL, 0));
    const risc_scene_profile_v1 *selected = fixture_profile->capability;
    assert(selected->preferred_format == fixture_format);
    risc_provider_dependency_v1 dependencies[] = {
        {"display.output", 1, &fixture_display},
        {"input.touch.raw", 1, &fixture_touch},
        {"input.navigation", 1, &fixture_navigation},
        {"platform.clock", 1, &fixture_clock},
        {RISC_SCENE_PROFILE_CAPABILITY, 1, selected}
    };
    assert(fixture_host->start(dependencies, sizeof(dependencies) / sizeof(dependencies[0])));
    calc_reset(&fixture_oracle);
    app_main();
    fixture_same(&fixture_oracle, &state);
    assert(fixture_phase == FIXTURE_FINISHED && fixture_position == strlen(fixture_sequence));
    assert(fixture_refreshes == fixture_position && fixture_actions == fixture_position);
    assert(fixture_policy_requests == 2 * fixture_refreshes);
    assert(fixture_policy_dispatches == fixture_policy_requests);
    assert(fixture_info_calls == 1 + fixture_policy_dispatches);
    assert(fixture_subscriptions == fixture_info_calls && fixture_unsubscriptions == fixture_subscriptions);
    assert(fixture_grants == 1 && fixture_releases == 1 && !fixture_retains && !session);
    assert(!fixture_surface_held && !fixture_presenting && !fixture_subscribed && !fixture_nav_claimed);
    assert(fixture_acquires == fixture_frames + fixture_surface_releases);
    assert(fixture_completed_frames == fixture_frames && fixture_rasterized_frames == fixture_frames);
    assert(fixture_cancelled_gestures == 1);
    assert(fixture_confirm_presses == (fixture_buttons ? fixture_actions : 0));
    assert(fixture_held_frames == fixture_confirm_presses * 2);
    assert(fixture_touch_edges == 3 + (fixture_buttons ? 0 : 2 * fixture_actions));
    assert(fixture_host->quiesce() && fixture_profile->quiesce());
    fixture_host->stop(); fixture_profile->stop();
    if (state.error != CALC_OK || strcmp(state.text, fixture_expected)) {
        fprintf(stderr, "%s -> %s (error %u), expected %s\n", fixture_sequence,
                state.text, (unsigned)state.error, fixture_expected);
        return 1;
    }
    printf("{\"text\":\"%s\",\"value\":%" PRId64 ",\"accumulator\":%" PRId64
           ",\"repeat_value\":%" PRId64 ",\"pending\":%d,\"repeat\":%d,"
           "\"editing\":%d,\"waiting\":%d,\"error\":%d,\"refreshes\":%u,"
           "\"frames\":%u,\"draws\":%u,\"completed_frames\":%u,\"raster_bytes\":%" PRIu64
           ",\"actions\":%u,\"scene_opens\":%u,\"policy_handoffs\":%u,"
           "\"cancelled_gestures\":%u,\"held_confirm_frames\":%u,\"touch_edges\":%u,"
           "\"pixel_format\":%u,\"deferred_focus_renders\":%u}\n",
           state.text, state.value, state.accumulator, state.repeat_value,
           state.pending, state.repeat, state.editing, state.waiting, state.error,
           fixture_refreshes, fixture_frames, fixture_rasterized_frames, fixture_completed_frames,
           fixture_pixel_bytes, fixture_actions, fixture_info_calls, fixture_policy_dispatches,
           fixture_cancelled_gestures, fixture_held_frames, fixture_touch_edges, fixture_format,
           fixture_deferred_focus_renders);
    return 0;
}

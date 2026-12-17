#pragma once
#include "CountdownAppStore.h"
#include "CountdownControlV1.h"
#include "RiscProviderV2.h"
const risc_driver_v2 *countdown_app_raw_engine(uint32_t);
const risc_driver_v2 *countdown_app_utc_engine(uint32_t);
typedef struct {
    countdown_app_store_v1 store;
    const risc_driver_v2 *engine;
} countdown_app_control_v1;
static inline const countdown_control_api_v1 *countdown_app_control_open(
    countdown_app_control_v1 *c,bool utc,const risc_key_value_v1 *storage,
    const void *clock,const void *scheduler) {
    if(!c||c->engine||!clock||!scheduler||!countdown_app_store_bind(&c->store,storage,utc))return NULL;
    const risc_driver_v2 *engine=utc?countdown_app_utc_engine(2):countdown_app_raw_engine(2);
    const risc_provider_dependency_v1 dependencies[]={
        {RISC_BOUND_KEY_VALUE_CAPABILITY,1,&c->store.port},
        {"alarm.service",utc?2u:1u,scheduler},
        {utc?"platform.realtime":"rtc.clock",utc?1u:2u,clock}};
    if(!engine||!engine->start(dependencies,3))return NULL;
    c->engine=engine;return engine->capability;
}
static inline bool countdown_app_control_close(countdown_app_control_v1 *c) {
    if(!c||!c->engine)return true;
    if(!c->engine->quiesce())return false;
    c->engine->stop();*c=(countdown_app_control_v1){0};return true;
}

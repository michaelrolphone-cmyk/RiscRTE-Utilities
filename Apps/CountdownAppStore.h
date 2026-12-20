#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "RiscKeyValueV1.h"
#include "RiscBoundKeyValueV1.h"

typedef struct {
    const risc_key_value_v1 *source;
    const char *key;
    risc_bound_key_value_v1 port;
} countdown_app_store_v1;

static inline int32_t countdown_app_store_status(int32_t rc) {
    switch (rc) {
    case RISC_KEY_VALUE_OK: return RISC_BOUND_KEY_VALUE_OK;
    case RISC_KEY_VALUE_NOT_FOUND: return RISC_BOUND_KEY_VALUE_NOT_FOUND;
    case RISC_KEY_VALUE_BUFFER_SMALL: return RISC_BOUND_KEY_VALUE_BUFFER_SMALL;
    case RISC_KEY_VALUE_INVALID: return RISC_BOUND_KEY_VALUE_INVALID;
    case RISC_KEY_VALUE_CONTEXT: return RISC_BOUND_KEY_VALUE_CONTEXT;
    default: return RISC_BOUND_KEY_VALUE_IO;
    }
}
static inline int32_t countdown_app_store_get(void *ctx,const char *key,void *dst,
                                               uint32_t cap,uint32_t *size) {
    const countdown_app_store_v1 *s=ctx;
    if(size)*size=0;
    if(!s||!s->source||!key||strcmp(key,s->key)||!size||!dst)return RISC_BOUND_KEY_VALUE_INVALID;
    int32_t rc=countdown_app_store_status(s->source->get(s->source->context,key,dst,cap,size));
    if(rc==RISC_BOUND_KEY_VALUE_OK&&*size>cap){*size=0;return RISC_BOUND_KEY_VALUE_IO;}
    if(rc!=RISC_BOUND_KEY_VALUE_OK&&rc!=RISC_BOUND_KEY_VALUE_BUFFER_SMALL)*size=0;
    return rc;
}
static inline int32_t countdown_app_store_put(void *ctx,const char *key,const void *src,uint32_t size) {
    const countdown_app_store_v1 *s=ctx;
    if(!s||!s->source||!key||strcmp(key,s->key)||!src||!size||
        size>RISC_KEY_VALUE_BLOB_MAX)return RISC_BOUND_KEY_VALUE_INVALID;
    return countdown_app_store_status(s->source->put(s->source->context,key,src,size));
}
/* The caller holds the Countdown application's existing namespace grant for
 * this invocation. The adapter neither acquires nor refreshes authority. */
static inline bool countdown_app_store_bind(countdown_app_store_v1 *s,
                                            const risc_key_value_v1 *v,bool utc) {
    if(!s||!v||v->api_version!=RISC_KEY_VALUE_API_V1||v->struct_size<sizeof(*v)||
        !v->get||!v->put)return false;
    *s=(countdown_app_store_v1){.source=v,.key=utc?"timer_utc_cfg":"timer_cfg",
        .port={RISC_BOUND_KEY_VALUE_API_V1,sizeof(s->port),s,countdown_app_store_get,countdown_app_store_put}};
    return true;
}

#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef struct {bool (*request_launch)(const char*);} risc_runtime_api_v1;
static inline const risc_runtime_api_v1*risc_runtime_get_api(uint32_t v){(void)v;return NULL;}

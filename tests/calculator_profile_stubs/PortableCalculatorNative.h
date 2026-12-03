#pragma once
#include <stdbool.h>
#include <stdint.h>
extern unsigned fixture_frames;
static inline void portable_calculator_native_begin(void){}
static inline void portable_calculator_native_layout(uint64_t id){(void)id;}
static inline void portable_calculator_native_present(bool full){(void)full;fixture_frames++;}
static inline bool portable_calculator_native_ready(uint64_t*g,uint64_t*s){*g=1;*s=1;return true;}

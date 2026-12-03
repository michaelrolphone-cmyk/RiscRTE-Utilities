#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#define NOVA_CYAN 1u
#define NOVA_DIM 2u
#define NOVA_WHITE 3u
#define NOVA_TEXT 4u
#define NOVA_CAP 5u
extern unsigned fixture_draws,fixture_frames;
static inline void portable_nova_begin(void){fixture_draws++;}
static inline int portable_nova_measure(unsigned face,const char*s){(void)face;return (int)strlen(s)*4;}
static inline void portable_nova_native_text(unsigned face,int x,int y,int w,const char*s,uint32_t c){(void)face;(void)x;(void)y;(void)w;(void)s;(void)c;fixture_draws++;}
static inline void portable_nova_native_round(int x,int y,int w,int h,int r,uint32_t c){(void)x;(void)y;(void)w;(void)h;(void)r;(void)c;fixture_draws++;}
static inline void portable_nova_native_fill(int x,int y,int w,int h,uint32_t c){(void)x;(void)y;(void)w;(void)h;(void)c;fixture_draws++;}
static inline void portable_nova_header(const char*s){(void)s;fixture_draws++;}
static inline void portable_nova_center(unsigned f,int x,int y,int w,const char*s,uint32_t c){portable_nova_native_text(f,x,y,w,s,c);}
static inline void portable_nova_button(int x,int y,int w,int h,const char*s,bool selected){(void)s;portable_nova_native_round(x,y,w,h,0,selected);}
static inline bool portable_nova_hit(int x,int y,int l,int t,int w,int h){return x>=l&&y>=t&&x<l+w&&y<t+h;}

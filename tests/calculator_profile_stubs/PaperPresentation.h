#pragma once
#include <stdbool.h>
#include <stdint.h>
#define PAPER_TEXT_CLOCK 2u
#define PAPER_TEXT_LITERAL 4u
typedef struct {bool valid,cancelled,tap_eligible,down,began,released;int x,y;} springboard_contact;
typedef struct {
 void (*begin)(void);
 void (*text)(int,int,int,const char*,unsigned,bool,bool);
 int (*measure)(const char*,bool);
 void (*contact)(springboard_contact*);
} paper_presentation;
const paper_presentation *paper_presentation_get(void);

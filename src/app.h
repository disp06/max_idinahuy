#pragma once
#include <vitasdk.h>
#include <stdint.h>
#include <stddef.h>
#define ROOT "ux0:data/maxim/"
#define VOICE ROOT "voice/"
#define SOFT __attribute__((pcs("aapcs")))
void logmsg(const char*,...);
void fatal_error(const char*,...);
void draw_status(const char*,const char*);
int voice_init(void);
int speak_text(char*);
extern _Atomic unsigned heard;
extern unsigned cursor;
int next_text(char *out);
int data_sync(void);
extern _Atomic int stop_requested;

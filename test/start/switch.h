/* just enough of libnx to draw overlay.c's pictures on the PC */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
typedef uint64_t u64; typedef uint32_t u32; typedef int Result;
typedef struct { void *address; size_t size; } PlFontData;
enum { PlServiceType_User, PlSharedFontType_Standard };
#define R_SUCCEEDED(r) ((r) == 0)
static inline Result plInitialize(int t) { (void)t; return 0; }
static inline Result plGetSharedFontByType(PlFontData *d, int t) { (void)t; FILE *f = fopen("test.ttf", "rb"); static char b[4 << 20]; d->size = fread(b, 1, sizeof(b), f); d->address = b; fclose(f); return 0; }
#define HidNpadButton_A (1ull<<1)
#define HidNpadButton_AnyDown (1ull<<2)
#define HidNpadButton_AnyLeft (1ull<<3)
#define HidNpadButton_AnyRight (1ull<<4)
#define HidNpadButton_AnyUp (1ull<<5)
#define HidNpadButton_B (1ull<<6)
#define HidNpadButton_L (1ull<<7)
#define HidNpadButton_Plus (1ull<<8)
#define HidNpadButton_R (1ull<<9)
#define HidNpadButton_StickRDown (1ull<<10)
#define HidNpadButton_StickRUp (1ull<<11)

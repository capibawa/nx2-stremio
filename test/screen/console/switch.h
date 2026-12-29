/* switch.h - as much of the console as nx/screen.c and nx/start.c ask for, for console.c. It takes the place of libounce's here */
#pragma once
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef uint32_t Result, Handle;
typedef pthread_mutex_t Mutex;
typedef pthread_cond_t CondVar;
typedef int64_t s64;
typedef int PadState, GsvSync, Vi2Layer, NWindow, Service;
typedef struct { int name; } Vi2Display;
typedef struct { u32 pixel_format; } GsvImageLayout;
typedef struct { int at; } Vi2Dependency;
typedef struct { u32 interval_numerator, interval_denominator; } Vi2PresentOptions;
typedef struct { u64 refresh_rates, refresh_rates_secondary, hdr_output_formats; } Vi2DisplayModeCapability;
typedef struct { u64 addr, size; } MemoryInfo;
#define NX_NORETURN __attribute__((noreturn))
#define R_FAILED(rc) ((rc) != 0)
#define R_SUCCEEDED(rc) ((rc) == 0)
#define tipcDispatchInOut(service, command, in, out) fake_ask(command, &(out))
Result fake_ask(int command, void *out);
NWindow *nwindowGetDefault(void);
Result nwindowSetModeDimensions(NWindow *w, u32 a, u32 b, u32 c, u32 d);
Result nwindowSetDimensions(NWindow *w, u32 width, u32 height);
Result nwindowGetDimensions(NWindow *w, u32 *width, u32 *height);
Result nwindowGetVi2Display(NWindow *w, Vi2Display **display);
Service *vi2GetServiceSession(void);
Handle threadGetCurHandle(void);
void svcSleepThread(int64_t ns);
void mutexLock(Mutex *m);
void mutexUnlock(Mutex *m);
void condvarWait(CondVar *c, Mutex *m);
void condvarWakeOne(CondVar *c);
Result gsvOpenSync(GsvSync *s);
Result gsvSyncCheckNative(GsvSync *s, Vi2Dependency *d, bool *shown);
Result vi2QueryDisplayRefreshRate(Vi2Display *d, u32 *hz, bool *variable);
Result vi2QueryDisplayModeCapability(Vi2Display *d, Vi2DisplayModeCapability *can);
Result vi2QueryDisplayBufferMaxResolution(Vi2Display *d, u32 *level);
Result vi2SetDisplay120HzCapability(Vi2Display *d, bool on);
bool mutexTryLock(Mutex *m);
void consoleInit(void *c);
void consoleExit(void *c);
bool appletMainLoop(void);
void padUpdate(PadState *pad);
u64 padGetButtonsDown(PadState *pad);
enum { HidNpadButton_A = 1, HidNpadButton_B = 2, HidNpadButton_Plus = 4 };
#define CUR_THREAD_HANDLE 0
Result svcSetThreadPriority(Handle thread, int priority);

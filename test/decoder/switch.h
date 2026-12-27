/* As much of libnx as video_nx2.c uses, for test.c on a PC. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64; typedef u32 Result;
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define KERNELRESULT(x) 0xea01
static inline void armDCacheFlush(void *p, size_t n) {}

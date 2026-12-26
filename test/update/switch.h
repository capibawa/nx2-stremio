/* just enough of libnx to run update.c on the PC, with a card like the console's: a file system that replaces no file, and a power cut before
 * the change number CUT */
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <openssl/evp.h>
typedef uint64_t u64; typedef uint8_t u8; typedef int Result;
typedef pthread_mutex_t Mutex; typedef pthread_t Thread;
typedef EVP_MD_CTX *Sha256Context;
#define SHA256_HASH_SIZE 32
#define R_SUCCEEDED(r) ((r) == 0)
#define R_FAILED(r) ((r) != 0)
#define mutexLock pthread_mutex_lock
#define mutexUnlock pthread_mutex_unlock
static void (*thread_body)(void *);
static void *thread_run(void *arg) { thread_body(arg); return NULL; }
static inline Result threadCreate(Thread *t, void (*fn)(void *), void *a, void *b, size_t c, int d, int e) { (void)t, (void)a, (void)b, (void)c, (void)d, (void)e; thread_body = fn; return 0; }
static inline Result threadStart(Thread *t) { return pthread_create(t, NULL, thread_run, NULL); }
static inline Result threadWaitForExit(Thread *t) { return pthread_join(*t, NULL); }
static inline Result threadClose(Thread *t) { (void)t; return 0; }
static inline Result socketInitializeDefault(void) { return 0; }
static inline void socketExit(void) {}
static inline void appletSetAutoSleepDisabled(int on) { (void)on; }
static inline void svcSleepThread(u64 ns) { usleep(ns / 1000); }
static inline u64 armGetSystemTick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static inline u64 armTicksToNs(u64 t) { return t; }
static inline void sha256ContextCreate(Sha256Context *c) { *c = EVP_MD_CTX_new(); EVP_DigestInit(*c, EVP_sha256()); }
static inline void sha256ContextUpdate(Sha256Context *c, const void *p, size_t n) { EVP_DigestUpdate(*c, p, n); }
static inline void sha256ContextGetHash(Sha256Context *c, u8 *out) { EVP_DigestFinal(*c, out, NULL); EVP_MD_CTX_free(*c); }
static inline void change(void) { static int n; if (getenv("CUT") && ++n == atoi(getenv("CUT"))) _exit(9); }
static inline int card_rename(const char *a, const char *b) { change(); if (!access(b, F_OK)) { errno = EEXIST; return -1; } return rename(a, b); }
static inline int card_remove(const char *a) { if (access(a, F_OK)) return -1; change(); return remove(a); }
#define rename card_rename
#define remove card_remove

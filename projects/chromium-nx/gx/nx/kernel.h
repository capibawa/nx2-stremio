/* kernel.h - between kernel.c, what the Linux kernel asks of the console, and
 * host_nx.c, which starts it. */
#pragma once
#include <switch.h>

/* What the kernel asked for, counted. */
enum {
	KERNEL_SEM_UP, KERNEL_SEM_DOWN, KERNEL_SEM_WAIT, KERNEL_TIMER_SET,
	KERNEL_MUTEX_LOCK, KERNEL_THREAD_CREATE, KERNEL_COUNTS
};
extern unsigned long kernel_counts[KERNEL_COUNTS];

/* host_nx.c: a thread is there, for its reports of who is where; and one of the
 * kernel's, which may run on every core. */
void host_know_thread(Handle thread, const char *what);
void host_kernel_thread(Handle thread, const char *what);
void host_kernel_print(const char *text, int len);
void host_kernel_panic(void);

/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_LKL_BARRIER_H
#define _ASM_LKL_BARRIER_H

/*
 * gx: LKL has none of its own, and the generic ones only hold back the
 * compiler. The kernel is on one processor, but its virtio devices are other
 * threads of the host on other cores: on ARM the network's thread could see a
 * new entry in the ring before what the entry says, and write a packet where
 * the entry before it had pointed, in memory that was somebody else's by then.
 */
#ifdef __aarch64__
#define mb()	asm volatile("dmb ish" : : : "memory")
#define rmb()	asm volatile("dmb ishld" : : : "memory")
#define wmb()	asm volatile("dmb ishst" : : : "memory")
#endif

#include <asm-generic/barrier.h>

#endif

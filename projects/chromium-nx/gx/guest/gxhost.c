/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * libgxhost.so: the functions of gxhost.h. The code is in the host, which the
 * guest cannot link with, so each function here is an index into a table of the
 * host's addresses. They are asked for when the library is loaded.
 *
 * The host is entered at one place, `enter`, with the function to run in x16.
 * Arguments and results pass through untouched.
 */
#include <unistd.h>

#define FUNCTIONS(F) \
	F(gx_audio_stream_open) F(gx_audio_stream_write) F(gx_audio_stream_queued) \
	F(gx_audio_stream_drop) F(gx_audio_stream_pause) F(gx_audio_stream_close) \
	F(gx_picture_show) F(gx_picture_place) \
	F(gx_video_available) F(gx_video_open) F(gx_video_describe) F(gx_video_send) F(gx_video_receive) \
	F(gx_video_copy) F(gx_video_show) F(gx_video_flush) F(gx_video_close) \
	F(gx_start_say) F(gx_start_ask) F(gx_card_app)

/* The host's system calls for this (gx.h). */
enum { FIND_FUNCTION = 0x47580001, WAY_IN = 0x47580002 };
enum { ENTER, NOT_THERE };      /* what WAY_IN is asked for */

static const char *const names[] = {
#define NAME(function) #function,
	FUNCTIONS(NAME)
};
enum { COUNT = sizeof(names) / sizeof(names[0]) };

__attribute__((visibility("hidden"))) struct {
	void *enter, *functions[COUNT];
} gxhost_table;

__asm__(".text\n"
	".balign 4\n"
	"to_host:\n"                    /* x16: the function's place in the table */
	"	adrp x17, gxhost_table\n"
	"	add x17, x17, :lo12:gxhost_table\n"
	"	ldr x16, [x17, x16]\n"
	"	ldr x17, [x17]\n"
	"	br x17\n"
	".set place, 0\n"
#define STUB(function) \
	".set place, place + 8\n" \
	".globl " #function "\n" \
	".type " #function ", %function\n" \
	#function ":\n" \
	"	mov x16, #place\n" \
	"	b to_host\n" \
	".size " #function ", . - " #function "\n"
	FUNCTIONS(STUB));

/* Before other constructors, which may already call the functions. */
__attribute__((constructor(101))) static void find_functions(void)
{
	void *not_there = (void *)syscall(WAY_IN, NOT_THERE);

	gxhost_table.enter = (void *)syscall(WAY_IN, ENTER);
	for (int i = 0; i < COUNT; i++) {
		void *function = (void *)syscall(FIND_FUNCTION, names[i]);

		gxhost_table.functions[i] = function ? function : not_there;
	}
}

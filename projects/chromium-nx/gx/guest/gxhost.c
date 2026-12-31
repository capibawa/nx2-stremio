/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * libgxhost.so: the functions of gxhost.h.
 */
#define FUNCTIONS(F) \
	F(gx_audio_stream_open) F(gx_audio_stream_write) F(gx_audio_stream_queued) \
	F(gx_audio_stream_drop) F(gx_audio_stream_pause) F(gx_audio_stream_close) \
	F(gx_picture_show) F(gx_picture_place) \
	F(gx_video_available) F(gx_video_open) F(gx_video_describe) F(gx_video_send) F(gx_video_receive) \
	F(gx_video_copy) F(gx_video_show) F(gx_video_drop) F(gx_video_flush) F(gx_video_close) \
	F(gx_start_say) F(gx_start_ask) F(gx_card_app)

#include "host_functions.h"

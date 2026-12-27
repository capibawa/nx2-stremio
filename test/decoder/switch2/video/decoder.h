#pragma once
#include <switch.h>
typedef enum { ViddecCodec_H264 = 0, ViddecCodec_Vp9 = 1, ViddecCodec_Av1 = 3, ViddecCodec_Vp8 = 4 } ViddecCodec;
enum { ViddecTilingMode_BlockLinear = 2 };
typedef struct { ViddecCodec codec; u32 width, height, image_count, frame_rate; int tiling; u32 color_policy; u64 max_sample_size; const void *codec_config; size_t codec_config_size; } VideoDecoderConfig;
typedef struct { u32 width, height; s64 timestamp_ns; bool end_of_stream; int tiling; const u8 *planes[2]; u32 pitches[2]; u32 slot; } VideoFrame;
typedef struct { struct { uint16_t block[4]; } planes[2]; } GsvCpuImageDescriptor;
typedef struct { void *backing; u64 backing_size; GsvCpuImageDescriptor descriptor; } VideoDecoderImage;
typedef struct { void *fake; VideoDecoderImage images[8]; } VideoDecoder;
Result videoDecoderCreate(VideoDecoder *d, const VideoDecoderConfig *c);
Result videoDecoderSubmit(VideoDecoder *d, const void *s, size_t n, s64 t, bool end, u64 timeout);
Result videoDecoderGetFrame(VideoDecoder *d, VideoFrame *out, u64 timeout);
Result videoDecoderCopyFrame(VideoDecoder *d, const VideoFrame *f, u8 *y, size_t yp, u8 *uv, size_t uvp);
void videoDecoderReleaseFrame(VideoDecoder *d, VideoFrame *f);
Result videoDecoderFlush(VideoDecoder *d);
void videoDecoderClose(VideoDecoder *d);

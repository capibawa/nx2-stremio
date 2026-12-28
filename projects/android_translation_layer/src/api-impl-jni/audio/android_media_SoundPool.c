#include <stdio.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_media_SoundPool.h"

/* GTK would play the files with GStreamer, which this build is without, and a missing part of it ends the app.
 * Until there is another way out for short sounds, loading and playing fail as Android says they may: with 0. */

JNIEXPORT jlong JNICALL Java_android_media_SoundPool_native_1constructor(JNIEnv *env, jclass this)
{
	fprintf(stderr, "SoundPool: short sounds are not played\n");
	return 0;
}

JNIEXPORT jint JNICALL Java_android_media_SoundPool_nativeLoad(JNIEnv *env, jclass this, jlong pool, jstring path)
{
	return 0;
}

JNIEXPORT jint JNICALL Java_android_media_SoundPool_nativePlay(JNIEnv *env, jclass this, jlong pool, jint soundID)
{
	return 0;
}

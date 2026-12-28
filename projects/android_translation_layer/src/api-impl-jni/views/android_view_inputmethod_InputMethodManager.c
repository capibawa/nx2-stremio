#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_view_inputmethod_InputMethodManager.h"

/* gx: edits a text with the console's keyboard (gx.h) */
#define GX_SYS_ASK_TEXT 0x47580003

JNIEXPORT jstring JNICALL Java_android_view_inputmethod_InputMethodManager_nativeAskText(JNIEnv *env, jclass class, jstring text_jstr)
{
	char text[2048];
	const char *initial = (*env)->GetStringUTFChars(env, text_jstr, NULL);
	int length = snprintf(text, sizeof(text), "%s", initial);
	(*env)->ReleaseStringUTFChars(env, text_jstr, initial);
	if (length >= sizeof(text)) {
		fprintf(stderr, "keyboard: a text of %d bytes is too long to edit\n", length);
		return NULL;
	}
	long result = syscall(GX_SYS_ASK_TEXT, text, sizeof(text));
	if (result < 0)
		perror("keyboard");
	return result > 0 ? _JSTRING(text) : NULL;
}

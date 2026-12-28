#include <gtk/gtk.h>

#include "../defines.h"
#include "../util.h"
#include "qrcodegen.h"

#include "../generated_headers/android_webkit_WebView.h"

/* The QR code of a text: a byte for each of its squares, row by row, 1 for the dark ones. NULL if the text is too long. */
JNIEXPORT jbyteArray JNICALL Java_android_webkit_WebView_native_1code(JNIEnv *env, jclass class, jstring text)
{
	uint8_t code[qrcodegen_BUFFER_LEN_MAX], temporary[qrcodegen_BUFFER_LEN_MAX];
	const char *utf = (*env)->GetStringUTFChars(env, text, NULL);
	bool made = qrcodegen_encodeText(utf, temporary, code, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
	                                 qrcodegen_Mask_AUTO, true);
	jbyteArray squares;
	int side;

	(*env)->ReleaseStringUTFChars(env, text, utf);
	if (!made)
		return NULL;
	side = qrcodegen_getSize(code);
	squares = (*env)->NewByteArray(env, side * side);
	for (int y = 0; y < side; y++) {
		jbyte row[side];

		for (int x = 0; x < side; x++)
			row[x] = qrcodegen_getModule(code, x, y);
		(*env)->SetByteArrayRegion(env, squares, y * side, side, row);
	}
	return squares;
}

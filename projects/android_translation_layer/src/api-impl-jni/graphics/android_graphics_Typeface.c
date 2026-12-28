#include <fontconfig/fontconfig.h>

#include <fontconfig/fcfreetype.h>
#include <gtk/gtk.h>
#include <pango/pangocairo.h>
#include <pango/pangofc-fontmap.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_graphics_Typeface.h"

static gboolean fonts_changed(gpointer data)
{
	pango_fc_font_map_config_changed(PANGO_FC_FONT_MAP(pango_cairo_font_map_get_default()));
	return G_SOURCE_REMOVE;
}

/* Makes a font known to Pango. Returns "weight italic family", or null (and the log says why).
 * Fontconfig only takes files, so there is one for each font, named after its contents. */
JNIEXPORT jstring JNICALL Java_android_graphics_Typeface_native_1load(JNIEnv *env, jclass clazz, jbyteArray font)
{
	static GMutex lock;
	static GHashTable *loaded; /* checksum -> what was returned */
	char *sum, *known, *copy;
	GError *error = NULL;
	gsize length = (*env)->GetArrayLength(env, font);
	jbyte *data = (*env)->GetByteArrayElements(env, font, NULL);

	sum = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)data, length);
	g_mutex_lock(&lock);
	if (!loaded)
		loaded = g_hash_table_new(g_str_hash, g_str_equal);
	known = g_hash_table_lookup(loaded, sum);
	if (!known) {
		int count = 0;
		FcPattern *pattern = NULL;
		FcChar8 *family = NULL;
		double weight = FC_WEIGHT_REGULAR;
		int slant = FC_SLANT_ROMAN;

		char *dir = g_build_filename(g_get_user_cache_dir(), "atl-fonts", NULL);
		g_mkdir_with_parents(dir, 0755);
		copy = g_strdup_printf("%s/%s.ttf", dir, sum);
		g_free(dir);
		if (!g_file_test(copy, G_FILE_TEST_EXISTS) && !g_file_set_contents(copy, (char *)data, length, &error)) {
			g_warning("Typeface: %s", error->message);
			g_error_free(error);
		} else if ((pattern = FcFreeTypeQuery((FcChar8 *)copy, 0, NULL, &count))
		           && FcPatternGetString(pattern, FC_FAMILY, 0, &family) == FcResultMatch
		           && FcConfigAppFontAddFile(NULL, (FcChar8 *)copy)) {
			FcPatternGetDouble(pattern, FC_WEIGHT, 0, &weight);
			FcPatternGetInteger(pattern, FC_SLANT, 0, &slant);
			known = g_strdup_printf("%d %d %s", FcWeightToOpenType((int)weight), slant != FC_SLANT_ROMAN, family);
			g_hash_table_insert(loaded, g_strdup(sum), known);
			if (g_main_context_is_owner(g_main_context_default()))
				fonts_changed(NULL);
			else
				g_idle_add_full(G_PRIORITY_HIGH, fonts_changed, NULL, NULL);
		} else {
			g_warning("Typeface: %s is not a font that can be used", copy);
		}
		if (pattern)
			FcPatternDestroy(pattern);
		g_free(copy);
	}
	g_mutex_unlock(&lock);
	(*env)->ReleaseByteArrayElements(env, font, data, JNI_ABORT);
	g_free(sum);
	return known ? _JSTRING(known) : NULL;
}

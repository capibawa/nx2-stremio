#ifndef ANDROID_PAINT_H
#define ANDROID_PAINT_H

#include <jni.h>

#include "pango/pango-layout.h"
#include <gdk/gdk.h>
#include <gsk/gsk.h>
#include <gtk/gtk.h>
#include <pango/pango.h>

#include "AndroidShader.h"

struct AndroidPaint {
	GdkRGBA color;
	GskStroke *gsk_stroke;
	PangoFontDescription *font;
	PangoAlignment alignment;
	GdkRGBA tint; /* with use_color_filter: takes the place of the color, the alphas are multiplied */
	struct AndroidShader *shader; /* NULL: use color */
	bool is_fill : 1;
	bool is_stroke : 1;
	bool use_color_filter : 1;
	bool underline : 1;
	bool strike_thru : 1;
	float letter_spacing; /* in ems */
};

void android_paint_init(void);
/* what the paint says about text besides the font and the color; NULL: nothing */
PangoAttrList *android_paint_text_attributes(struct AndroidPaint *paint);
PangoLayout *android_paint_create_layout(JNIEnv *env, struct AndroidPaint *paint, jstring text, bool rtl);
void android_paint_draw_layout(struct AndroidPaint *paint, GtkSnapshot *snapshot, PangoLayout *layout, const GdkRGBA *color);
/* like Skia's: distances from the baseline, up is negative */
struct android_font_metrics {
	float top, ascent, descent, bottom, leading;
};
void android_paint_get_metrics(struct AndroidPaint *paint, struct android_font_metrics *metrics);

#endif

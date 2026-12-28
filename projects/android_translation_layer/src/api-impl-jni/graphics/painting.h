#ifndef PAINTING_H
#define PAINTING_H

#include <gdk/gdk.h>

/* call once GTK is initialized */
void painting_init(void);

/* for a texture that will be drawn, on the thread that made it: what else its first drawing would wait for */
void painting_prepare(GdkTexture *texture);

#endif

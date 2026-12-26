#include "../../gxsrc/gx/overlay.c"
int wl_width = 1280, wl_height = 720; float wl_scale = 1.5f; int wl_portrait(void) { return 0; }
/* t < TEXTS: a line "done|buttons|text" each, \n written as such; pictures s0.ppm ... */
int main(void)
{
	static uint32_t p[1920 * 1080];
	char l[600];

	for (int i = 0; fgets(l, sizeof(l), stdin); i++) {
		char t[600], n[20], *o = t, *b, *w; FILE *f;
		l[strcspn(l, "\n")] = 0;
		for (char *c = l; *c; c++) if (c[0] == '\\' && c[1] == 'n') { *o++ = '\n'; c++; } else *o++ = *c;
		*o = 0; b = strchr(t, '|'); *b++ = 0; w = strchr(b, '|'); *w++ = 0;
		int done = atoi(t), bar = done != -2, top, bottom;
		overlay_start(p, 1920, 1920, 1080, w, bar, *b ? b : NULL);
		if (bar)
			overlay_start_bar(p, 1920, 1920, 1080, done < 0 ? 0.3f : 0, done < 0 ? 0.55f : done / 100.0f, &top, &bottom);
		snprintf(n, 20, "s%d.ppm", i); f = fopen(n, "wb"); fprintf(f, "P6 1920 1080 255\n");
		for (int k = 0; k < 1920 * 1080; k++) fwrite(&p[k], 1, 3, f);
		fclose(f);
	}
	return 0;
}

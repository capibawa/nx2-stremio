/* libfirst.so, which libsecond.so needs: made as Android's are, so without a C library */
extern int order[4], started;
int printf(const char *, ...);
int in_first = 7;
static int hidden = 5;
int *pointer = &hidden;   /* R_AARCH64_RELATIVE */
int same(void) { return 1; }
int only_first(void) { return *pointer; }
int dlclose(void *library) { return 99; }   /* its own function comes before the one that stands in */
int own(void) { return dlclose(0); }
__attribute__((constructor)) static void start(void) { order[started++] = 1; }
int order[4], started;

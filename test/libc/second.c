/* libsecond.so */
#define RTLD_NEXT ((void *)-1L)
extern int in_first, order[4], started;
extern struct file { char room[152]; } __sF[3];
int same(void) { return 2; }
int only_first(void);
int nowhere(void) __attribute__((weak));
int open64(const char *path, int flags, ...); long lseek64(int file, long offset, int from); int fputs(const char *text, struct file *file); void *dlsym(void *library, const char *name); int *__errno(void); int close(int file);
__attribute__((constructor)) static void start(void) { order[started++] = 2; }
int (*table[])(void) = { same, only_first, nowhere };
int second(void)
{
	int file = open64("/tmp/libsecond.so", 0), (*next)(void) = (int (*)(void))dlsym(RTLD_NEXT, "same");

	if (file < 0 || lseek64(file, 0, 2) < 1000 || close(file)) return 1;
	if (open64("/none", 0) != -1 || *__errno() != 2) return 2;
	if (in_first != 7 || table[0]() != 2 || table[1]() != 5 || table[2]) return 3;
	if (!next || next() != 1 || dlsym(0, "nowhere") || !dlsym(0, "getpid")) return 4;
	if (order[0] != 1 || order[1] != 2 || started != 2) return 5;
	return fputs("written by libsecond.so\n", &__sF[1]) < 0 ? 6 : 0;
}

/* env: variables are set while other threads look for one: none may fault, and each is found with what it was given */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int done, wrong;
static void *look(void *x)
{
	while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
		const char *value = getenv("KNOWN");
		if (!value || strspn(value, "0123456789") != strlen(value) || getenv("UNKNOWN")) __atomic_store_n(&wrong, 1, __ATOMIC_RELAXED);
		free(malloc(1 + rand() % 4000));	/* takes what was freed */
	}
	return x;
}
int main(void)
{
	pthread_t t[3]; char name[20], value[20];
	setenv("KNOWN", "0", 1);
	for (int i = 0; i < 3; i++) pthread_create(&t[i], 0, look, 0);
	for (int i = 0; i < 1500; i++) {
		sprintf(name, "NAME%d", i); sprintf(value, "%d", i);
		if (setenv(name, value, 1) || setenv("KNOWN", value, 1) || setenv(name, "other", 0) || strcmp(getenv(name), value) || strcmp(getenv("KNOWN"), value)) wrong = 1;
	}
	__atomic_store_n(&done, 1, __ATOMIC_RELEASE);
	for (int i = 0; i < 3; i++) pthread_join(t[i], 0);
	unsetenv("NAME7");
	if (getenv("NAME7") || strcmp(getenv("NAME8"), "8") || setenv("", "x", 1) != -1 || errno != EINVAL || setenv("A=B", "x", 1) != -1) wrong = 1;
	puts(wrong ? "wrong" : "ok");
	return wrong;
}

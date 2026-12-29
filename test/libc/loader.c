/* loader: opens libsecond.so, which is made as the app's libraries are, with bionic_translation, and looks at what it gets */
#include <stdio.h>
#include <string.h>
#include "bionic_translation/linker/dlfcn.h"
#define CHECK(x) do { if (!(x)) { bad++; printf("wrong: %s (%s)\n", #x, bionic_dlerror()); } } while (0)
static int seen;
static int count(struct dl_phdr_info *info, size_t size, void *name) { seen += !!strstr(info->dlpi_name, name); return 0; }
int main(void)
{
	int bad = 0, (*second)(void), (*same)(void); void *library; Dl_info info;

	bionic_app_folder("/tmp/app");
	CHECK(library = bionic_dlopen("/system/lib64/libsecond.so", RTLD_NOW));
	if (!library) return 1;
	CHECK(library == bionic_dlopen("/tmp/app/lib/libsecond.so", RTLD_LAZY));
	CHECK((second = bionic_dlsym(library, "second")) && !second());
	CHECK((same = bionic_dlsym(library, "same")) && same() == 2);
	CHECK(bionic_dlsym(library, "only_first") && !bionic_dlsym(library, "nowhere") && bionic_dlerror() && !bionic_dlerror());
	CHECK(bionic_dlsym(library, "open") == bionic_dlsym(RTLD_DEFAULT, "bionic_open") && !bionic_dlsym_own(library, "open"));
	CHECK(bionic_dladdr((char *)second + 4, &info) && !strcmp(info.dli_sname, "second") && info.dli_saddr == second && !strcmp(info.dli_fname, "/tmp/app/lib/libsecond.so"));
	CHECK((same = bionic_dlsym(bionic_dlopen("libfirst.so", RTLD_NOW), "own")) && same() == 99);
	bionic_dl_iterate_phdr(count, "/libsecond.so"); CHECK(seen == 1);
	CHECK(!bionic_dlclose(library) && !second());
	CHECK(!bionic_dlopen("libbad.so", RTLD_NOW) && strstr(bionic_dlerror(), "nothing has not_there"));
	CHECK(!bionic_dlopen("libnone.so", RTLD_NOW) && bionic_dlerror() && bionic_dlopen("libm.so", RTLD_NOW));
	puts(bad ? "wrong" : "ok");
	return bad;
}

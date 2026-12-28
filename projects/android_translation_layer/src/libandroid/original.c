#define _GNU_SOURCE
#include <dlfcn.h>
#include <elf.h>
#include <glib.h>

#include "original.h"

/* the linker for Android libraries (libdl_bio) */
struct soinfo;
void *bionic_dlopen(const char *name, int flags);
void *bionic_dlsym(void *library, const char *name);
int bionic_dladdr(const void *address, Dl_info *info);
Elf64_Sym *apkenv_lookup_in_library(struct soinfo **library, const char *name);

void *original(struct original_library *library, const char *name)
{
	struct soinfo *found;
	Elf64_Sym *symbol;

	if (!g_atomic_pointer_get(&library->handle)) {
		void *handle = bionic_dlopen(library->name, RTLD_LAZY);
		Dl_info info;

		if (!handle || !bionic_dladdr(bionic_dlsym(handle, library->symbol), &info))
			g_error("%s calls the layer but is not to be found", library->name);
		library->base = (unsigned long)info.dli_fbase;
		g_atomic_pointer_set(&library->handle, handle);
	}
	found = library->handle;
	symbol = apkenv_lookup_in_library(&found, name);
	if (!symbol)
		g_error("%s has no %s", library->name, name);
	return (void *)(library->base + symbol->st_value);
}

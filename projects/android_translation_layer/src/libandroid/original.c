#include <dlfcn.h>
#include <glib.h>

#include "original.h"

/* the loader of Android's libraries (bionic_translation) */
void *bionic_dlopen(const char *name, int flags);
void *bionic_dlsym_own(void *library, const char *name);

void *original(struct original_library *library, const char *name)
{
	void *handle = g_atomic_pointer_get(&library->handle), *function;

	if (!handle) {
		handle = bionic_dlopen(library->name, RTLD_LAZY);
		if (!handle)
			g_error("%s calls the layer but is not to be found", library->name);
		g_atomic_pointer_set(&library->handle, handle);
	}
	function = bionic_dlsym_own(handle, name);
	if (!function)
		g_error("%s has no %s", library->name, name);
	return function;
}

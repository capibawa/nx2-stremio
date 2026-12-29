#pragma once
/*
 * What Android's libraries get for dlopen() and its kin, and what the runtime
 * and the layer open them with. RTLD_* have the same values in musl.
 */
#include <dlfcn.h>
#include <link.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The folder of an app: libraries in it are Android's, all others the system's.
 * One that is asked for without a folder is looked for in its folder lib. */
void bionic_app_folder(const char *folder);

void *bionic_dlopen(const char *name, int flags);
void *bionic_dlsym(void *library, const char *name);
int bionic_dlclose(void *library);
const char *bionic_dlerror(void);
int bionic_dladdr(const void *address, Dl_info *info);
int bionic_dl_iterate_phdr(int (*tell)(struct dl_phdr_info *, size_t, void *), void *data);

/* As bionic_dlsym(), for one of the app's libraries, but only what is in itself: never a bionic_* function in its place. */
void *bionic_dlsym_own(void *library, const char *name);

#ifdef __cplusplus
}
#endif

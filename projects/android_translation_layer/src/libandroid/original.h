#pragma once

/*
 * A function of one of the app's own libraries that has a bionic_* one in
 * front of it: the linker, and bionic_dlsym(), would give that one.
 */
struct original_library {
	const char *name;
	void *handle;
};
void *original(struct original_library *library, const char *name);

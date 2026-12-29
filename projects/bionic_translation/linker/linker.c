/*
 * Copyright (C) 2008 The Android Open Source Project
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 * OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
 * OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
/*
 * The loader of Android's libraries: ARM64's, in a program of musl's. musl's
 * own loader cannot open them, since they want another C library: here each
 * name that they lack is first looked for with bionic_ in front of it.
 * Rewritten in December 2026 for what the libraries in Stremio's app have. One
 * with more (storage of its own for each thread, packed tables) is refused.
 * As with musl, one that is open stays: so only bionic_dlopen() needs a lock.
 */
#define _GNU_SOURCE
#include <elf.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dlfcn.h"

#define PAGE 4096UL
#define PAGE_START(x) ((x) & ~(PAGE - 1))
#define PAGE_END(x) PAGE_START((x) + PAGE - 1)

struct library {
	struct library *next;
	char *path;
	char *base;
	size_t size;
	const Elf64_Phdr *phdr;
	int phnum;

	const Elf64_Sym *symbols;
	const char *strings;
	/* DT_GNU_HASH: the names in it */
	const uint64_t *bloom;
	const uint32_t *buckets, *chains;
	uint32_t bloom_size, bloom_shift, bucket_count, first;

	const Elf64_Rela *rela, *plt;
	size_t rela_count, plt_count;
	void (**init)(void);
	size_t init_count;

	struct library **needed;   /* those of the app's */
	int needed_count;
	bool started;
};

static struct library *libraries;   /* linked, each after those that it needs */
static pthread_mutex_t lock = { { { PTHREAD_MUTEX_RECURSIVE } } };   /* a library's start opens others */
static char app[PATH_MAX], app_libraries[PATH_MAX];
static _Thread_local char error_text[256];
static _Thread_local const char *error;

static void fail(const char *format, ...)
{
	va_list list;

	va_start(list, format);
	vsnprintf(error_text, sizeof(error_text), format, list);
	va_end(list);
	error = error_text;
}

void bionic_app_folder(const char *folder)
{
	char path[PATH_MAX];

	/* lib can be a link to elsewhere */
	snprintf(path, sizeof(path), "%s/lib", folder);
	if (!realpath(folder, app) || !realpath(path, app_libraries))
		fprintf(stderr, "bionic_translation: no folder %s: %m\n", path);
}

static bool in_folder(const char *path, const char *folder)
{
	size_t length = strlen(folder);

	return length && !strncmp(path, folder, length) && path[length] == '/';
}

/* ---- names ---- */

static uint32_t hash_of(const char *name)
{
	uint32_t hash = 5381;

	while (*name)
		hash = hash * 33 + (unsigned char)*name++;
	return hash;
}

static const Elf64_Sym *find_symbol(const struct library *l, const char *name, uint32_t hash)
{
	uint64_t word = l->bloom[hash / 64 % l->bloom_size];
	uint32_t i;

	if (!(word >> hash % 64 & word >> (hash >> l->bloom_shift) % 64 & 1))
		return NULL;
	i = l->buckets[hash % l->bucket_count];
	if (!i)
		return NULL;
	do {
		const Elf64_Sym *s = &l->symbols[i];

		if ((l->chains[i - l->first] | 1) == (hash | 1) && s->st_shndx != SHN_UNDEF && !strcmp(l->strings + s->st_name, name))
			return s;
	} while (!(l->chains[i++ - l->first] & 1));
	return NULL;
}

static struct library *first_library(void)
{
	return __atomic_load_n(&libraries, __ATOMIC_ACQUIRE);
}

static struct library *next_library(const struct library *l)
{
	return __atomic_load_n(&l->next, __ATOMIC_ACQUIRE);
}

/* What stands in for a function of Android's: ours has its name with bionic_ in
 * front. One that ends in 64 is the same as without, as files are never small here. */
static void *stand_in(const char *name)
{
	char ours[80];   /* longer ones there are none of, but C++ names in thousands */
	int length = snprintf(ours, sizeof(ours), "bionic_%s", name);
	void *found;

	if (length >= (int)sizeof(ours))
		return NULL;
	found = dlsym(RTLD_DEFAULT, ours);
	if (!found && !strcmp(ours + length - 2, "64")) {
		ours[length - 2] = 0;
		found = dlsym(RTLD_DEFAULT, ours);
	}
	return found;
}

/* The system's own: then it is as good as Android's. */
static void *of_the_system(const char *name)
{
	size_t length = strlen(name);
	void *found = dlsym(RTLD_DEFAULT, name);
	char plain[80];

	if (!found && length > 2 && length < sizeof(plain) && !strcmp(name + length - 2, "64")) {
		snprintf(plain, sizeof(plain), "%.*s", (int)length - 2, name);
		found = dlsym(RTLD_DEFAULT, plain);
	}
	return found;
}

/* The address of a name that a library uses. */
static bool resolve(const struct library *l, uint32_t index, char **address)
{
	const Elf64_Sym *s = &l->symbols[index];
	const char *name = l->strings + s->st_name;
	uint32_t hash;

	/* Its own comes first, as on Android: nearly all are, tens of thousands. */
	if (s->st_shndx != SHN_UNDEF) {
		*address = l->base + s->st_value;
		return true;
	}
	if ((*address = stand_in(name)))
		return true;
	hash = hash_of(name);
	for (int i = 0; i < l->needed_count; i++) {
		const Elf64_Sym *found = find_symbol(l->needed[i], name, hash);

		if (found) {
			*address = l->needed[i]->base + found->st_value;
			return true;
		}
	}
	if ((*address = of_the_system(name)) || ELF64_ST_BIND(s->st_info) == STB_WEAK)
		return true;
	fail("%s: nothing has %s", l->path, name);
	return false;
}

static bool relocate(const struct library *l, const Elf64_Rela *rela, size_t count)
{
	uint32_t last = 0;
	char *address = NULL;

	for (const Elf64_Rela *r = rela; r < rela + count; r++) {
		uint32_t index = ELF64_R_SYM(r->r_info);
		char **place = (char **)(l->base + r->r_offset);

		switch (ELF64_R_TYPE(r->r_info)) {
		case R_AARCH64_RELATIVE:
			*place = l->base + r->r_addend;
			break;
		case R_AARCH64_ABS64:
		case R_AARCH64_GLOB_DAT:
		case R_AARCH64_JUMP_SLOT:
			/* They are sorted by name. */
			if (index != last && !resolve(l, index, &address))
				return false;
			last = index;
			*place = address + r->r_addend;
			break;
		default:
			fail("%s: relocations of type %u are not known here", l->path, (unsigned)ELF64_R_TYPE(r->r_info));
			return false;
		}
	}
	return true;
}

/* ---- from the file into memory ---- */

static int protection(const Elf64_Phdr *p)
{
	return (p->p_flags & PF_R ? PROT_READ : 0) | (p->p_flags & PF_W ? PROT_WRITE : 0) | (p->p_flags & PF_X ? PROT_EXEC : 0);
}

static bool map_segment(const struct library *l, int fd, const Elf64_Phdr *p)
{
	char *start = l->base + PAGE_START(p->p_vaddr), *file_end = l->base + p->p_vaddr + p->p_filesz, *end = l->base + p->p_vaddr + p->p_memsz;
	char *mapped_end = (char *)PAGE_END((uintptr_t)file_end);

	if (p->p_filesz && mmap(start, file_end - start, protection(p), MAP_PRIVATE | MAP_FIXED, fd, PAGE_START(p->p_offset)) == MAP_FAILED)
		return false;
	/* what the file does not have is zero: the rest of the last page, then whole pages */
	if (p->p_filesz && (p->p_flags & PF_W))
		memset(file_end, 0, mapped_end - file_end);
	if (!p->p_filesz)
		mapped_end = start;
	return end <= mapped_end || mmap(mapped_end, end - mapped_end, protection(p), MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS, -1, 0) != MAP_FAILED;
}

static bool map_library(struct library *l, int fd)
{
	_Alignas(Elf64_Ehdr) char header[PAGE];
	const Elf64_Ehdr *e = (void *)header;
	const Elf64_Phdr *p = (void *)(header + sizeof(*e));
	ssize_t length = pread(fd, header, sizeof(header), 0);

	if (length < (ssize_t)sizeof(*e) || memcmp(e->e_ident, ELFMAG, SELFMAG) || e->e_ident[EI_CLASS] != ELFCLASS64 || e->e_machine != EM_AARCH64 ||
	    e->e_type != ET_DYN || e->e_phoff != sizeof(*e) || sizeof(*e) + e->e_phnum * sizeof(*p) > (size_t)length) {
		fail("%s is not a library for ARM64", l->path);
		return false;
	}
	for (int i = 0; i < e->e_phnum; i++)
		if (p[i].p_type == PT_LOAD && PAGE_END(p[i].p_vaddr + p[i].p_memsz) > l->size)
			l->size = PAGE_END(p[i].p_vaddr + p[i].p_memsz);
	l->base = mmap(NULL, l->size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (l->base == MAP_FAILED) {
		l->base = NULL;
		fail("%s: no memory for it: %m", l->path);
		return false;
	}
	for (int i = 0; i < e->e_phnum; i++)
		if (p[i].p_type == PT_LOAD && !map_segment(l, fd, &p[i])) {
			fail("%s: %m", l->path);
			return false;
		}
	l->phdr = (void *)(l->base + e->e_phoff);
	l->phnum = e->e_phnum;
	return true;
}

/* ---- opening ---- */

static struct library *load(const char *path);

/* The path of an app's library, or false: then it is one of the system's. */
static bool find_file(const char *name, char *path)
{
	char asked[PATH_MAX];

	if (!strchr(name, '/')) {
		snprintf(asked, sizeof(asked), "%s/%s", app_libraries, name);
		name = asked;
	}
	return realpath(name, path) && (in_folder(path, app) || in_folder(path, app_libraries));
}

static bool link_library(struct library *l)
{
	const Elf64_Dyn *dynamic = NULL;
	const uint32_t *hash = NULL;
	const char *relro = NULL;
	size_t relro_size = 0;
	int count = 0;

	for (int i = 0; i < l->phnum; i++) {
		const Elf64_Phdr *p = &l->phdr[i];

		if (p->p_type == PT_DYNAMIC)
			dynamic = (void *)(l->base + p->p_vaddr);
		if (p->p_type == PT_GNU_RELRO) {
			relro = l->base + p->p_vaddr;
			relro_size = p->p_memsz;
		}
		if (p->p_type == PT_TLS) {
			fail("%s has storage for each thread, which is not known here", l->path);
			return false;
		}
	}
	for (const Elf64_Dyn *d = dynamic; d && d->d_tag != DT_NULL; d++) {
		void *at = l->base + d->d_un.d_ptr;
		size_t size = d->d_un.d_val;

		switch (d->d_tag) {
		case DT_NEEDED: count++; break;
		case DT_SYMTAB: l->symbols = at; break;
		case DT_STRTAB: l->strings = at; break;
		case DT_GNU_HASH: hash = at; break;
		case DT_RELA: l->rela = at; break;
		case DT_RELASZ: l->rela_count = size / sizeof(*l->rela); break;
		case DT_JMPREL: l->plt = at; break;
		case DT_PLTRELSZ: l->plt_count = size / sizeof(*l->plt); break;
		case DT_INIT_ARRAY: l->init = at; break;
		case DT_INIT_ARRAYSZ: l->init_count = size / sizeof(*l->init); break;
		case DT_INIT: case DT_FINI: case DT_REL: case DT_RELR: case DT_TEXTREL: case 0x6000000f /* DT_ANDROID_REL */: case 0x60000011 /* DT_ANDROID_RELA */: case 0x6fffe000 /* DT_ANDROID_RELR */:
			fail("%s has an entry %#lx, which is not known here", l->path, (unsigned long)d->d_tag);
			return false;
		}
	}
	if (!l->symbols || !l->strings || !hash) {
		fail("%s has no table of names", l->path);
		return false;
	}
	l->bucket_count = hash[0];
	l->first = hash[1];
	l->bloom_size = hash[2];
	l->bloom_shift = hash[3];
	l->bloom = (void *)(hash + 4);
	l->buckets = (void *)(l->bloom + l->bloom_size);
	l->chains = l->buckets + l->bucket_count;

	l->needed = calloc(count, sizeof(*l->needed));
	for (const Elf64_Dyn *d = dynamic; d->d_tag != DT_NULL; d++) {
		const char *name = l->strings + d->d_un.d_val;
		char path[PATH_MAX];

		if (d->d_tag != DT_NEEDED)
			continue;
		if (find_file(name, path)) {
			struct library *other = load(path);

			if (!other)
				return false;
			l->needed[l->needed_count++] = other;
		} else {
			/* If there is none, a name that nothing has says so. */
			dlopen(name, RTLD_NOW | RTLD_GLOBAL);
		}
	}
	if (!relocate(l, l->plt, l->plt_count) || !relocate(l, l->rela, l->rela_count))
		return false;
	return !relro || !mprotect((void *)PAGE_START((uintptr_t)relro), PAGE_START((uintptr_t)relro + relro_size) - PAGE_START((uintptr_t)relro), PROT_READ);
}

/* The library with this path, which is opened if it is not yet. */
static struct library *load(const char *path)
{
	struct library *l, **end;
	int fd;

	for (l = libraries; l; l = l->next)
		if (!strcmp(l->path, path))
			return l;
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fail("%s: %m", path);
		return NULL;
	}
	l = calloc(1, sizeof(*l));
	l->path = strdup(path);
	if (!map_library(l, fd) || !link_library(l)) {
		if (l->base)
			munmap(l->base, l->size);
		free(l->needed);
		free(l->path);
		free(l);
		l = NULL;
	}
	close(fd);
	if (l) {
		for (end = &libraries; *end; end = &(*end)->next)
			;
		__atomic_store_n(end, l, __ATOMIC_RELEASE);
	}
	return l;
}

static void start(struct library *l)
{
	if (l->started)
		return;
	l->started = true;
	for (int i = 0; i < l->needed_count; i++)
		start(l->needed[i]);
	for (size_t i = 0; i < l->init_count; i++)
		if (l->init[i] && l->init[i] != (void *)-1)
			l->init[i]();
}

/* ---- what the libraries call ---- */

static struct library *library_of(const void *handle)
{
	struct library *l = first_library();

	while (l && l != handle)
		l = next_library(l);
	return l;
}

static struct library *library_at(const void *address)
{
	struct library *l = first_library();

	while (l && (size_t)((const char *)address - l->base) >= l->size)
		l = next_library(l);
	return l;
}

void *bionic_dlopen(const char *name, int flags)
{
	char path[PATH_MAX];
	void *found;

	if (name && !strncmp(name, "/system/lib64/", 14))
		name += 14;
	pthread_mutex_lock(&lock);
	if (name && find_file(name, path)) {
		found = load(path);
		if (found)
			start(found);
	} else {
		found = dlopen(name, flags & (RTLD_LAZY | RTLD_NOW) ? flags : flags | RTLD_NOW);
		if (!found)
			fail("%s", dlerror());
	}
	pthread_mutex_unlock(&lock);
	return found;
}

void *bionic_android_dlopen_ext(const char *name, int flags, const void *info)
{
	return bionic_dlopen(name, flags);
}

int bionic_dlclose(void *handle)
{
	return library_of(handle) ? 0 : dlclose(handle);
}

const char *bionic_dlerror(void)
{
	const char *last = error;

	error = NULL;
	return last;
}

static void *find_in(const struct library *l, const char *name, uint32_t hash)
{
	const Elf64_Sym *s = find_symbol(l, name, hash);

	return s ? l->base + s->st_value : NULL;
}

static void *find_in_needed(const struct library *l, const char *name, uint32_t hash)
{
	void *found = NULL;

	for (int i = 0; !found && i < l->needed_count; i++)
		found = find_in(l->needed[i], name, hash);
	for (int i = 0; !found && i < l->needed_count; i++)
		found = find_in_needed(l->needed[i], name, hash);
	return found;
}

void *bionic_dlsym_own(void *handle, const char *name)
{
	return find_in(handle, name, hash_of(name));
}

void *bionic_dlsym(void *handle, const char *name)
{
	const struct library *l = handle == RTLD_NEXT ? library_at(__builtin_return_address(0)) : library_of(handle);
	uint32_t hash = hash_of(name);
	void *found = stand_in(name);

	if (!found && l && handle != RTLD_NEXT)
		found = find_in(l, name, hash);
	if (!found && l)
		found = find_in_needed(l, name, hash);
	if (!found && handle == RTLD_DEFAULT)
		for (l = first_library(); l && !found; l = next_library(l))
			found = find_in(l, name, hash);
	if (!found && (handle == RTLD_DEFAULT || handle == RTLD_NEXT))
		found = of_the_system(name);
	else if (!found && !l)
		found = dlsym(handle, name);
	if (!found)
		fail("nothing has %s", name);
	return found;
}

int bionic_dladdr(const void *address, Dl_info *info)
{
	const struct library *l = library_at(address);
	size_t offset;

	if (!l)
		return dladdr(address, info);
	offset = (const char *)address - l->base;
	*info = (Dl_info){ .dli_fname = l->path, .dli_fbase = l->base };
	for (uint32_t b = 0; b < l->bucket_count && !info->dli_sname; b++) {
		uint32_t i = l->buckets[b];

		if (!i)
			continue;
		do {
			const Elf64_Sym *s = &l->symbols[i];

			if (s->st_shndx != SHN_UNDEF && offset - s->st_value < s->st_size) {
				info->dli_sname = l->strings + s->st_name;
				info->dli_saddr = l->base + s->st_value;
			}
		} while (!(l->chains[i++ - l->first] & 1));
	}
	return 1;
}

/* C++ exceptions find their way with this. */
int bionic_dl_iterate_phdr(int (*tell)(struct dl_phdr_info *, size_t, void *), void *data)
{
	int count = 0, result;

	for (struct library *l = first_library(); l; l = next_library(l))
		count++;
	for (struct library *l = first_library(); l; l = next_library(l)) {
		struct dl_phdr_info info = { .dlpi_addr = (uintptr_t)l->base, .dlpi_name = l->path, .dlpi_phdr = l->phdr, .dlpi_phnum = l->phnum, .dlpi_adds = count };

		if ((result = tell(&info, sizeof(info), data)))
			return result;
	}
	return dl_iterate_phdr(tell, data);
}

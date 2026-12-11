/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#ifndef OSCAP_OFFLINE_ROOT_H
#define OSCAP_OFFLINE_ROOT_H

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

/* Borrowed from the probe session while a probe is collecting an object. */
extern _Thread_local int offline_root_fd;

struct offline_root_directory {
	int fd;
	struct offline_root_directory *parent;
};

static inline struct offline_root_directory *offline_root_pop(struct offline_root_directory *dir)
{
	struct offline_root_directory *parent = dir->parent;
	close(dir->fd);
	free(dir);
	return parent;
}

static inline ssize_t offline_root_readlink(int dir, int entry, const char *name, char *target, size_t size)
{
	struct statfs fs;
	if (fstatfs(entry, &fs) < 0)
		return -1;
	if (fs.f_type == PROC_SUPER_MAGIC) {
		struct stat parent;
		if (fstat(dir, &parent) < 0)
			return -1;
		/* Procfs mixes ordinary and magic links. Only resolve the known
		 * ordinary aliases in the procfs root (inode 1). */
		if (parent.st_ino != 1 ||
		    (strcmp(name, "self") != 0 && strcmp(name, "thread-self") != 0 &&
		     strcmp(name, "mounts") != 0 && strcmp(name, "net") != 0)) {
			errno = ELOOP;
			return -1;
		}
	}
	return readlinkat(entry, "", target, size);
}

/* Resolve one component at a time without letting the kernel follow links.
 * Keep the directories on the walk so ".." never consults a host parent.
 * Unlike openat2, separate lookups cannot detect every concurrent rename. */
static inline int offline_root_openat_fallback(int root, const char *path, int flags)
{
	char pending[PATH_MAX];
	size_t length = strnlen(path, sizeof(pending));
	if (length == 0 || length == sizeof(pending)) {
		errno = length == 0 ? ENOENT : ENAMETOOLONG;
		return -1;
	}
	memcpy(pending, path, length + 1);

	struct offline_root_directory base = { .fd = root };
	struct offline_root_directory *dir = &base;
	size_t offset = 0;
	unsigned int links = 0;
	int entry = -1;
	int result = -1;
	flags |= O_CLOEXEC;

	for (;;) {
		while (offset < length && pending[offset] == '/')
			++offset;
		size_t suffix_offset = offset;
		while (suffix_offset < length && pending[suffix_offset] != '/')
			++suffix_offset;
		size_t tail = suffix_offset;
		while (tail < length && pending[tail] == '/')
			++tail;
		/* length is the index of the terminating NUL in pending. */
		bool last = tail == length;
		/* A slash right after the component separates it from the rest
		 * of the path or, for the last component, requests a directory
		 * like the kernel does for a trailing slash. */
		bool directory = tail > suffix_offset;
		const char *component = pending + offset;
		char *suffix = pending + suffix_offset;
		*suffix = '\0';

		if (strcmp(component, "..") == 0) {
			if (dir != &base) {
				/* Looking up ".." requires search permission on this directory. */
				entry = openat(dir->fd, ".", O_PATH | O_DIRECTORY | O_CLOEXEC);
				if (entry < 0)
					break;
				close(entry);
				entry = -1;
				dir = offline_root_pop(dir);
			}
			component = ".";
		}
		if (*component == '\0')
			component = ".";
		if (!last && strcmp(component, ".") == 0) {
			offset = suffix_offset + 1;
			continue;
		}

		if (last && directory && strcmp(component, ".") != 0) {
			/* The trailing slash wins over the open flags: like
			 * openat2, resolve the last component even with
			 * O_NOFOLLOW and refuse O_CREAT with EISDIR, which
			 * also avoids creating a regular file. Pass O_DIRECTORY
			 * to the final open so the requirement is checked at
			 * the entry itself, without a lookup of "." inside the
			 * directory, which would need search permission. */
			if ((flags & (O_CREAT | O_PATH)) == O_CREAT) {
				errno = EISDIR;
				break;
			}
			flags |= O_DIRECTORY;
		}
		if (last && !directory && ((flags & O_NOFOLLOW) || (flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL))) {
			result = openat(dir->fd, component, flags | O_NOFOLLOW, 0);
			break;
		}

		entry = openat(dir->fd, component, O_PATH | O_NOFOLLOW | O_CLOEXEC);
		if (entry < 0) {
			if (last && errno == ENOENT && (flags & O_CREAT))
				result = openat(dir->fd, component, flags | O_NOFOLLOW, 0);
			break;
		}
		struct stat st;
		if (fstat(entry, &st) < 0)
			break;

		if (S_ISLNK(st.st_mode)) {
			if (++links > 40) {
				errno = ELOOP;
				break;
			}
			char target[PATH_MAX];
			ssize_t size = offline_root_readlink(dir->fd, entry, component, target, sizeof(target));
			if (size < 0)
				break;
			if (size == 0) {
				errno = ENOENT;
				break;
			}
			if (directory)
				*suffix = '/';
			size_t rest = length - suffix_offset;
			if ((size_t) size >= sizeof(pending) - rest) {
				errno = ENAMETOOLONG;
				break;
			}
			memmove(pending + size, suffix, rest + 1);
			memcpy(pending, target, size);
			length = (size_t) size + rest;
			if (target[0] == '/') {
				while (dir != &base)
					dir = offline_root_pop(dir);
			}
			close(entry);
			entry = -1;
			offset = 0;
			continue;
		}

		if ((!last || (flags & O_DIRECTORY)) && !S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			break;
		}
		if (last) {
			if (flags & O_PATH) {
				result = entry;
				entry = -1;
			} else {
				result = openat(dir->fd, component, flags | O_NOFOLLOW, 0);
			}
			break;
		}

		struct offline_root_directory *child = malloc(sizeof(*child));
		if (child == NULL)
			break;
		child->fd = entry;
		child->parent = dir;
		dir = child;
		entry = -1;
		offset = suffix_offset + 1;
	}

	int error = errno;
	if (entry >= 0)
		close(entry);
	while (dir != &base)
		dir = offline_root_pop(dir);
	errno = error;
	return result;
}

/* Version-zero kernel ABI, also usable when building with older headers. */
static inline int offline_root_openat(int root, const char *path, int flags)
{
#ifdef SYS_openat2
	enum {
		resolve_no_magiclinks = 0x02,
		resolve_in_root = 0x10,
	};
	struct {
		uint64_t flags;
		uint64_t mode;
		uint64_t resolve;
	} how = {
		.flags = flags | O_CLOEXEC,
		.resolve = resolve_in_root | resolve_no_magiclinks,
	};
	int fd = syscall(SYS_openat2, root, path, &how, sizeof(how));
	if (fd >= 0 || errno != ENOSYS)
		return fd;
#endif
	return offline_root_openat_fallback(root, path, flags);
}

static inline int offline_root_acquire(const char *prefix)
{
	if (offline_root_fd >= 0)
		return fcntl(offline_root_fd, F_DUPFD_CLOEXEC, 0);
	return open(prefix, O_PATH | O_DIRECTORY | O_CLOEXEC);
}

static inline int offline_root_open(const char *prefix, const char *path, int flags)
{
	if (prefix == NULL || *prefix == '\0')
		return open(path, flags);
	if (offline_root_fd >= 0)
		return offline_root_openat(offline_root_fd, path, flags);
	int root = offline_root_acquire(prefix);
	if (root < 0)
		return -1;
	int fd = offline_root_openat(root, path, flags);
	int error = errno;
	close(root);
	errno = error;
	return fd;
}

static inline FILE *offline_root_fopen(const char *prefix, const char *path)
{
	if (prefix == NULL || *prefix == '\0')
		return fopen(path, "r");
	int fd = offline_root_open(prefix, path, O_RDONLY | O_NONBLOCK);
	if (fd < 0)
		return NULL;
	FILE *stream = fdopen(fd, "r");
	if (stream == NULL)
		close(fd);
	return stream;
}

static inline DIR *offline_root_opendir(const char *prefix, const char *path)
{
	if (prefix == NULL || *prefix == '\0')
		return opendir(path);
	int fd = offline_root_open(prefix, path, O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return NULL;
	DIR *dir = fdopendir(fd);
	if (dir == NULL) {
		int error = errno;
		close(fd);
		errno = error;
	}
	return dir;
}
#endif
#endif

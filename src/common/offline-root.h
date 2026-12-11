/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#ifndef OSCAP_OFFLINE_ROOT_H
#define OSCAP_OFFLINE_ROOT_H

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Borrowed from the probe session while a probe is collecting an object. */
extern _Thread_local int offline_root_fd;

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
	return syscall(SYS_openat2, root, path, &how, sizeof(how));
#else
	errno = ENOSYS;
	return -1;
#endif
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

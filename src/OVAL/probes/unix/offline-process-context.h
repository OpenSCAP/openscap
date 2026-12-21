/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#ifndef OSCAP_OFFLINE_PROCESS_CONTEXT_H
#define OSCAP_OFFLINE_PROCESS_CONTEXT_H

#include <selinux/context.h>

#include "common/debug_priv.h"
#include "common/offline-root.h"

static inline context_t offline_process_context(const char *prefix, int pid)
{
	char path[64];
	snprintf(path, sizeof(path), "/proc/%d/attr/selinux/current", pid);
	FILE *stream = offline_root_fopen(prefix, path);
	if (stream == NULL && errno == ENOENT) {
		snprintf(path, sizeof(path), "/proc/%d/attr/current", pid);
		stream = offline_root_fopen(prefix, path);
	}
	if (stream == NULL)
		return NULL;

	char label[4096];
	size_t length = fread(label, 1, sizeof(label), stream);
	bool complete = !ferror(stream) && length < sizeof(label);
	fclose(stream);
	if (!complete)
		return NULL;

	while (length > 0 && (label[length - 1] == '\0' || label[length - 1] == '\n'))
		--length;
	if (length == 0 || memchr(label, '\0', length) || memchr(label, '\n', length))
		return NULL;
	label[length] = '\0';

	context_t context = context_new(label);
	if (context == NULL) {
		dD("Can't parse offline SELinux context for process %d", pid);
		return NULL;
	}
	if (!*context_user_get(context) || !*context_role_get(context) ||
	    !*context_type_get(context)) {
		context_free(context);
		return NULL;
	}
	return context;
}

#endif

/**
 * @file   sysctl_probe.c
 * @brief  implementation of the sysctl_object
 * @author "Daniel Kopecek" <dkopecek@redhat.com>
 */

/*
 * Copyright 2011 Red Hat Inc., Durham, North Carolina.
 * All Rights Reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 *
 * Authors:
 *      "Daniel Kopecek" <dkopecek@redhat.com>
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <probe/probe.h>
#include "probe-api.h"
#include "probe/entcmp.h"
#include "sysctl_probe.h"

#if defined(OS_FREEBSD)
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <sys/types.h>

#include "common/debug_priv.h"

#define SYSCTL_CMD "/sbin/sysctl -ae"
#define SYSCTL_VALUE_MAX (64 * 1024)
#elif defined(OS_APPLE)
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <sys/types.h>

#include "common/debug_priv.h"

/* On macOS sysctl(8) lives under /usr/sbin */
#define SYSCTL_CMD "/usr/sbin/sysctl -ae"
#define SYSCTL_VALUE_MAX (64 * 1024)
#endif

#if defined(OS_LINUX)

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <dirent.h>
#include "oval_fts.h"
#include <fcntl.h>
#include <unistd.h>
#include "common/debug_priv.h"

#define PROC_SYS_DIR "/proc/sys"
#define PROC_SYS_MAXDEPTH 7

int sysctl_probe_offline_mode_supported(void)
{
        return PROBE_OFFLINE_OWN;
}

int sysctl_probe_main(probe_ctx *ctx, void *probe_arg)
{
        OVAL_FTS    *ofts;
        OVAL_FTSENT *ofts_ent;

        SEXP_t *name_entity, *probe_in;
        SEXP_t *r0, *r1, *r2, *r3;
        SEXP_t *ent_attrs, *bh_entity, *path_entity, *filename_entity;
        oval_schema_version_t over;
        int over_cmp;

        const char *ipv6_conf_path = "/proc/sys/net/ipv6/conf/";
        size_t ipv6_conf_path_len = strlen(ipv6_conf_path);

        probe_in    = probe_ctx_getobject(ctx);
        name_entity = probe_obj_getent(probe_in, "name", 1);
        over        = probe_obj_get_platform_schema_version(probe_in);
        over_cmp    = oval_schema_version_cmp(over, OVAL_SCHEMA_VERSION(5.10));

        if (name_entity == NULL) {
                dE("Missing \"name\" entity in the input object");
                return (PROBE_ENOENT);
        }

        /*
         * prepare behaviors
         */
        ent_attrs = probe_attr_creat("max_depth",           r0 = SEXP_string_newf("%d", PROC_SYS_MAXDEPTH),
                                     "recurse_direction",   r1 = SEXP_string_new("down", 4),
                                     "recurse_file_system", r2 = SEXP_string_new("all", 3),
                                     "recurse", r3 = SEXP_string_new("symlinks and directories", 24),
                                     NULL);
        bh_entity = probe_ent_creat1("behaviors", ent_attrs, NULL);
        SEXP_free(r0);
        SEXP_free(r1);
        SEXP_free(r2);
        SEXP_free(r3);
        SEXP_free(ent_attrs);

        /*
         * prepare path, filename
         */
        ent_attrs = probe_attr_creat("operation", r0 = SEXP_number_newi(OVAL_OPERATION_EQUALS),
                                     NULL);
        path_entity = probe_ent_creat1("path", ent_attrs, r1 = SEXP_string_new(PROC_SYS_DIR, strlen(PROC_SYS_DIR)));
        SEXP_free(r0);
        SEXP_free(r1);
        SEXP_free(ent_attrs);

        ent_attrs = probe_attr_creat("operation", r0 = SEXP_number_newi(OVAL_OPERATION_PATTERN_MATCH),
                                     NULL);
        filename_entity = probe_ent_creat1("filename", ent_attrs, r1 = SEXP_string_new(".*", 2));
        SEXP_free(r0);
        SEXP_free(r1);
        SEXP_free(ent_attrs);

        /*
         * collect sysctls
         *  XXX: use direct access for the "equals" op
         */
        const char *prefix = getenv("OSCAP_PROBE_ROOT");
        ofts = oval_fts_open_prefixed(prefix, path_entity, filename_entity, NULL, bh_entity, probe_ctx_getresult(ctx));

        if (ofts == NULL) {
                SEXP_free(path_entity);
                SEXP_free(filename_entity);
                SEXP_free(bh_entity);
                SEXP_free(name_entity);

                if (prefix != NULL) {
                        DIR *d = opendir(prefix);
                        if (d != NULL) {
                                closedir(d);
                                return PROBE_ESUCCESS;
                        }
                        dW("Can't open prefix directory '%s': %s", prefix, strerror(errno));
                }

                dE("oval_fts_open_prefixed(%s, %s, %s, ...) failed", prefix, PROC_SYS_DIR, ".*");
                return PROBE_EFATAL;
        }

        while ((ofts_ent = oval_fts_read(ofts)) != NULL) {
                SEXP_t *se_mib;
                char    mibpath[PATH_MAX], *mib;
                size_t  miblen, mibstart;
                struct stat file_stat;

                snprintf(mibpath, sizeof mibpath, "%s/%s", ofts_ent->path, ofts_ent->file);

                /* Skip write-only files, eg. /proc/sys/net/ipv4/route/flush */
                int stat_fd = oval_fts_open_file(ofts, mibpath, O_PATH);
                int stat_result = stat_fd < 0 ? -1 : fstat(stat_fd, &file_stat);
                if (stat_fd >= 0)
                        close(stat_fd);
                if (stat_result == -1) {
                        dE("Stat failed on %s: %u, %s", mibpath, errno, strerror(errno));
                        oval_ftsent_free(ofts_ent);
                        continue;
                }
                /* the sysctl utility uses same condition in sysctl.c in ReadSetting() */
                if ((file_stat.st_mode & S_IRUSR) == 0) {
                        dD("Skipping write-only file %s", mibpath);
                        oval_ftsent_free(ofts_ent);
                        continue;
                }

                mibstart = 0;
                mibstart += strlen(PROC_SYS_DIR)+1;
                mib    = strdup(mibpath + mibstart);
                miblen = strlen(mib);

                while (miblen > 0) {
                        if(mib[miblen - 1] == '/')
                                mib[miblen - 1] = '.';
                        --miblen;
                }

                dD("MIB: %s", mib);
                se_mib = SEXP_string_new(mib, strlen(mib));
                free(mib);

                if (probe_entobj_cmp(name_entity, se_mib) == OVAL_RESULT_TRUE) {
                        FILE   *fp;
                        SEXP_t *item;
                        char    sysval[8192];
                        char   *sysvals[512];
                        long i, l;
                        size_t s;

                        dD("MIB match");

                        /*
                         * read sysctl value
                         */
                        int fd = oval_fts_open_file(ofts, mibpath, O_RDONLY | O_NONBLOCK);
                        fp = fd < 0 ? NULL : fdopen(fd, "r");
                        if (fp == NULL && fd >= 0)
                                close(fd);

                        if (fp == NULL) {
                                dE("Can't read sysctl value from \"%s\": %u, %s",
                                   mibpath, errno, strerror(errno));
                                goto fail_item;
                        }

                        l = fread(sysval, 1, sizeof sysval - 1, fp);

                        if (ferror(fp)) {
                                /* Linux 4.1.0 introduced a per-NIC IPv6 stable_secret file.
                                 * The stable_secret file cannot be read until it is set,
                                 * so we skip it when it is not readable. Otherwise we collect it.
                                 */
                                if (strncmp(ofts_ent->path, ipv6_conf_path, ipv6_conf_path_len) == 0 &&
                                                strcmp(ofts_ent->file, "stable_secret") == 0) {
                                        dD("Skipping file %s", mibpath);
                                        oval_ftsent_free(ofts_ent);
                                        SEXP_free(se_mib);
                                        fclose(fp);
                                        continue;
                                } else {
                                        dE("An error occurred when reading from \"%s\" (fp=%p): l=%ld, %u, %s",
                                                mibpath, fp, l, errno, strerror(errno));
                                        goto fail_item;
                                }
                        }

                        fclose(fp);

                        /* Skip empty values as sysctl tool does.
                         * See https://bugzilla.redhat.com/show_bug.cgi?id=1473207
                         */
                        if (l == 0) {
                                dD("Skipping file '%s' because it has no value.", mibpath);
                                oval_ftsent_free(ofts_ent);
                                SEXP_free(se_mib);
                                continue;
                        }

                        /*
                         * sanitize the value
                         *  - only printable and whitespace chars allowed
                         *  - remove the last '\n'
                         */
                        sysvals[0] = sysval;

                        for(s = 0, i = 0; i < l && s < sizeof sysvals/sizeof(char *) - 1; ++i) {
                                if ((!isprint(sysval[i]) && !isspace(sysval[i]))
                                    || (over_cmp >= 0 && sysval[i] == '\n' /* OVAL 5.10 and above */))
                                {
                                        sysval[i] = '\0';
                                        sysvals[++s] = sysval + i + 1;
                                }
                        }

                        if (sysval[l - 1] == '\n')
                                sysval[l - 1] = '\0';
                        else
                                sysval[l] = '\0';

                        if (strlen(sysvals[s]) == 0)
                                sysvals[s] = NULL;
                        else
                                sysvals[++s] = NULL;

                        if (over_cmp >= 0) {
                                /* Only in OVAL 5.10 and above */
                                item = probe_item_create(OVAL_UNIX_SYSCTL, NULL,
                                                         "name",  OVAL_DATATYPE_SEXP,   se_mib,
                                                         "value", OVAL_DATATYPE_STRING_M, sysvals,
                                                         NULL);
                        } else {
                                item = probe_item_create(OVAL_UNIX_SYSCTL, NULL,
                                                         "name",  OVAL_DATATYPE_SEXP,   se_mib,
                                                         "value", OVAL_DATATYPE_STRING, sysval,
                                                         NULL);
                        }

                        goto add_item;
                fail_item:
                        if (fp != NULL)
                                fclose(fp);

                        item = probe_item_create(OVAL_UNIX_SYSCTL, NULL, NULL);
                        probe_item_setstatus(item, SYSCHAR_STATUS_ERROR);
                add_item:
                        probe_item_collect(ctx, item);
                }

                oval_ftsent_free(ofts_ent);
                SEXP_free(se_mib);
        }

        oval_fts_close(ofts);
        SEXP_free(path_entity);
        SEXP_free(filename_entity);
        SEXP_free(bh_entity);
        SEXP_free(name_entity);

        return (0);
}

#elif defined(OS_FREEBSD) || defined(OS_APPLE)

static int sysctl_name_char(int ch)
{
	return isalnum((unsigned char) ch) || ch == '.' || ch == '_' ||
		ch == '%' || ch == '-';
}

static int sysctl_parse_line(char *line, char **mib, char **sysval)
{
	char *sep;
	size_t i, mib_len;

	sep = strchr(line, '=');
	if (sep == NULL)
		return 0;

	mib_len = (size_t)(sep - line);
	if (mib_len == 0 || !isalpha((unsigned char) line[0]))
		return 0;

	for (i = 0; i < mib_len; ++i) {
		if (!sysctl_name_char(line[i]))
			return 0;
	}

	*sep = '\0';
	*mib = line;
	*sysval = sep + 1;
	return 1;
}

static int sysctl_append_value(char **value, size_t *value_len, const char *line, int *truncated)
{
	size_t line_len, append_len, new_len;
	char *new_value;

	if (*truncated)
		return 0;

	line_len = strlen(line);
	if (*value_len >= SYSCTL_VALUE_MAX) {
		*truncated = 1;
		return 0;
	}

	append_len = line_len;
	if (*value_len + append_len > SYSCTL_VALUE_MAX)
		append_len = SYSCTL_VALUE_MAX - *value_len;

	new_len = *value_len + append_len + (*value_len > 0 ? 1 : 0) + 1;
	new_value = realloc(*value, new_len);
	if (new_value == NULL)
		return -1;

	*value = new_value;
	if (*value_len > 0)
		new_value[(*value_len)++] = '\n';

	memcpy(new_value + *value_len, line, append_len);
	*value_len += append_len;
	new_value[*value_len] = '\0';

	if (append_len < line_len)
		*truncated = 1;

	return 0;
}

static char *sysctl_sanitize_single_value(const char *value)
{
	size_t i, in_len, out_len = 0;
	char *sanitized;

	in_len = strlen(value);
	sanitized = malloc(in_len + 1);
	if (sanitized == NULL)
		return NULL;

	for (i = 0; i < in_len; ++i) {
		unsigned char ch = (unsigned char) value[i];

		if (!isprint(ch) && !isspace(ch))
			continue;

		sanitized[out_len++] = value[i];
	}

	while (out_len > 0 && sanitized[out_len - 1] == '\n')
		--out_len;

	sanitized[out_len] = '\0';
	return sanitized;
}

static int sysctl_sanitize_multi_value(const char *value, char **buffer_out, char ***values_out)
{
	size_t i, in_len, value_count = 0, value_index = 0;
	int in_value = 0;
	char *buffer;
	char **values;

	in_len = strlen(value);
	buffer = malloc(in_len + 1);
	if (buffer == NULL)
		return -1;

	memcpy(buffer, value, in_len + 1);

	for (i = 0; i < in_len; ++i) {
		unsigned char ch = (unsigned char) buffer[i];

		if ((!isprint(ch) && !isspace(ch)) || buffer[i] == '\n')
			buffer[i] = '\0';

		if (buffer[i] == '\0') {
			in_value = 0;
			continue;
		}

		if (!in_value) {
			++value_count;
			in_value = 1;
		}
	}

	if (value_count == 0)
		value_count = 1;

	values = calloc(value_count + 1, sizeof(char *));
	if (values == NULL) {
		free(buffer);
		return -1;
	}

	if (buffer[0] == '\0' && value_count == 1) {
		values[0] = buffer;
		*buffer_out = buffer;
		*values_out = values;
		return 0;
	}

	in_value = 0;
	for (i = 0; i < in_len; ++i) {
		if (buffer[i] == '\0') {
			in_value = 0;
			continue;
		}

		if (!in_value) {
			values[value_index++] = buffer + i;
			in_value = 1;
		}
	}

	*buffer_out = buffer;
	*values_out = values;
	return 0;
}

static int sysctl_collect_item(probe_ctx *ctx, SEXP_t *name_entity,
			       const char *mib, const char *sysval, int over_cmp)
{
	SEXP_t *item, *se_mib;
	char *sanitized_value = NULL;
	char *sanitized_buffer = NULL;
	char **sanitized_values = NULL;
	int ret = 0;

	se_mib = SEXP_string_new(mib, strlen(mib));
	if (!se_mib) {
		dE("Failed to allocate new SEXP_string for se_mib");
		return PROBE_ENOENT;
	}

	if (probe_entobj_cmp(name_entity, se_mib) == OVAL_RESULT_TRUE) {
		if (over_cmp >= 0) {
			if (sysctl_sanitize_multi_value(sysval, &sanitized_buffer, &sanitized_values) != 0) {
				dE("Failed to sanitize sysctl value list");
				ret = PROBE_ENOENT;
				goto cleanup;
			}

			item = probe_item_create(OVAL_UNIX_SYSCTL, NULL,
						 "name", OVAL_DATATYPE_SEXP, se_mib,
						 "value", OVAL_DATATYPE_STRING_M, sanitized_values,
						 NULL);
		} else {
			sanitized_value = sysctl_sanitize_single_value(sysval);
			if (sanitized_value == NULL) {
				dE("Failed to sanitize sysctl value");
				ret = PROBE_ENOENT;
				goto cleanup;
			}

			item = probe_item_create(OVAL_UNIX_SYSCTL, NULL,
						 "name", OVAL_DATATYPE_SEXP, se_mib,
						 "value", OVAL_DATATYPE_STRING, sanitized_value,
						 NULL);
		}

		if (!item) {
			dE("probe_item_create() returned a null item");
			ret = PROBE_ENOENT;
			goto cleanup;
		}

		probe_item_collect(ctx, item);
	}

cleanup:
	free(sanitized_value);
	free(sanitized_buffer);
	free(sanitized_values);
	SEXP_free(se_mib);
	return ret;
}

int sysctl_probe_offline_mode_supported(void)
{
        return PROBE_OFFLINE_NONE;
}

int sysctl_probe_main(probe_ctx *ctx, void *probe_arg)
{
        FILE *fp;
	char *output = NULL;
	size_t output_cap = 0;
	ssize_t output_len;
        SEXP_t *name_entity, *probe_in;
	oval_schema_version_t over;
	int over_cmp;
	int ret = 0;
	char *current_mib = NULL;
	char *current_value = NULL;
	size_t current_value_len = 0;
	int current_value_truncated = 0;

        probe_in    = probe_ctx_getobject(ctx);
        name_entity = probe_obj_getent(probe_in, "name", 1);
	over        = probe_obj_get_platform_schema_version(probe_in);
	over_cmp    = oval_schema_version_cmp(over, OVAL_SCHEMA_VERSION(5.10));

        if (name_entity == NULL) {
                dE("Missing \"name\" entity in the input object");
                return (PROBE_ENOENT);
        }

        /* FreeBSD's sysctl(8) uses undocumented, and potentially unstable,
         * kernel interfaces to obtain the list of system properties and values.
         * Hence we call the executable and parse its output rather than
         * implement the functionality ourselves which risks breakage if/when
         * the interfaces change.
         */
        fp = popen(SYSCTL_CMD, "r");

        if (!fp) {
                dE("Failed to open output of %s", SYSCTL_CMD);
                return (PROBE_EFATAL);
        }

        while ((output_len = getline(&output, &output_cap, fp)) != -1) {
		char *mib, *sysval, *newline;

		newline = strchr(output, '\n');
		if (newline != NULL)
			*newline = '\0';

		if (sysctl_parse_line(output, &mib, &sysval)) {
			if (current_mib != NULL) {
				ret = sysctl_collect_item(ctx, name_entity, current_mib,
							  current_value != NULL ? current_value : "",
							  over_cmp);
				if (ret != 0)
					goto cleanup;
			}

			free(current_mib);
			free(current_value);
			current_mib = strdup(mib);
			current_value = NULL;
			current_value_len = 0;
			current_value_truncated = 0;
			if (current_mib == NULL) {
				dE("Failed to allocate new sysctl name buffer");
				ret = PROBE_ENOENT;
				goto cleanup;
			}

			if (sysctl_append_value(&current_value, &current_value_len, sysval,
					       &current_value_truncated) != 0) {
				dE("Failed to append sysctl value");
				ret = PROBE_ENOENT;
				goto cleanup;
			}

			if (current_value_truncated)
				dD("Truncated sysctl value for %s to %d bytes", current_mib, SYSCTL_VALUE_MAX);

			continue;
		}

		if (current_mib == NULL)
			continue;

		if (sysctl_append_value(&current_value, &current_value_len, output,
				       &current_value_truncated) != 0) {
			dE("Failed to append sysctl continuation value");
			ret = PROBE_ENOENT;
			goto cleanup;
		}

		if (current_value_truncated)
			dD("Truncated sysctl value for %s to %d bytes", current_mib, SYSCTL_VALUE_MAX);
        }

	if (current_mib != NULL)
		ret = sysctl_collect_item(ctx, name_entity, current_mib,
					  current_value != NULL ? current_value : "",
					  over_cmp);

cleanup:
	free(output);
	free(current_mib);
	free(current_value);
        pclose(fp);
        return ret;
}

#else

int sysctl_probe_offline_mode_supported(void)
{
        return PROBE_OFFLINE_NONE;
}

int sysctl_probe_main(probe_ctx *ctx, void *probe_arg)
{
        return(PROBE_EOPNOTSUPP);
}

#endif

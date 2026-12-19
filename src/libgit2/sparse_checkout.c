/*
 * Copyright (C) the libgit2 contributors. All rights reserved.
 *
 * This file is part of libgit2, distributed under the GNU GPL v2 with
 * a Linking Exception. For full terms see the included COPYING file.
 */

#include "sparse_checkout.h"

#include "futils.h"
#include "hashmap_str.h"
#include "pool.h"
#include "trace.h"

/*
 * Cone mode sparse checkout, as described in git-sparse-checkout(1) and
 * implemented by git's dir.c (`add_pattern_to_hashsets` and
 * `path_matches_pattern_list`).
 *
 * A cone mode file has only these patterns:
 *
 *   /<star>      include the files in the root folder
 *   !/<star>/   but no folders below the root
 *   /dir/       include everything below "dir" (recursive)
 *   !/dir/<star>/  ...but only the files directly in "dir" (parent)
 *
 * Folders are kept in two sets, with a leading '/' and no trailing '/':
 * "recursive" folders, whose whole tree is included, and "parent"
 * folders, whose files (but no subfolders) are included.  If the file
 * has any other pattern, git warns and falls back to non-cone matching;
 * libgit2 does not support non-cone matching, so it treats sparse
 * checkout as inactive.
 */

/* folder -> number of times it was added (git's hashmap allows repeats) */
GIT_HASHMAP_STR_SETUP(git_sparse_checkout_countmap, size_t);

struct git_sparse_checkout {
	git_pool pool;
	git_sparse_checkout_countmap recursive;
	git_hashset_str parent;
	unsigned int ignore_case : 1,
	             full_cone : 1;
};

GIT_INLINE(bool) is_glob_special(char c)
{
	return c == '*' || c == '?' || c == '[' || c == '\\';
}

static void lowercase(char *s)
{
	for (; *s; s++)
		*s = (char)git__tolower(*s);
}

/*
 * Copy a pattern without its escape characters and without a trailing
 * "/<star>" (git's `dup_and_filter_pattern`).
 */
static char *filter_pattern(git_sparse_checkout *sc, const char *pattern)
{
	char *result, *set;
	const char *read;
	size_t count = 0;

	if ((result = git_pool_strdup(&sc->pool, pattern)) == NULL)
		return NULL;

	for (set = result, read = pattern; *read; read++, set++, count++) {
		if (*read == '\\' && read[1])
			read++;

		*set = *read;
	}

	*set = '\0';

	if (count > 2 && *(set - 1) == '*' && *(set - 2) == '/')
		*(set - 2) = '\0';

	if (sc->ignore_case)
		lowercase(result);

	return result;
}

/*
 * Glob characters are not allowed in a cone pattern, unless they are
 * escaped or are the "/<star>" at the end of a negative pattern.
 */
static bool has_unescaped_glob(const char *pattern)
{
	const char *prev = pattern, *cur = pattern + 1, *next = pattern + 2;

	for (; *cur; prev++, cur++, next++) {
		if (!is_glob_special(*cur) || *prev == '\\')
			continue;

		if (*cur == '\\' && is_glob_special(*next))
			continue;

		if (*prev == '/' && *cur == '*' && *next == '\0')
			continue;

		return true;
	}

	return false;
}

static int recursive_add(git_sparse_checkout *sc, const char *key)
{
	size_t count = 0;

	git_sparse_checkout_countmap_get(&count, &sc->recursive, key);
	return git_sparse_checkout_countmap_put(&sc->recursive, key, count + 1);
}

static int recursive_remove_one(git_sparse_checkout *sc, const char *key)
{
	size_t count = 0;

	git_sparse_checkout_countmap_get(&count, &sc->recursive, key);

	if (count > 1)
		return git_sparse_checkout_countmap_put(
			&sc->recursive, key, count - 1);

	return git_sparse_checkout_countmap_remove(&sc->recursive, key);
}

/*
 * Add one line of the file (git's `parse_path_pattern` followed by
 * `add_pattern_to_hashsets`).  Sets `*is_cone` to false if the line is
 * not a cone mode pattern.
 */
static int add_pattern(bool *is_cone, git_sparse_checkout *sc, char *p)
{
	bool negative = false, mustbedir = false;
	size_t len;
	char *key;

	if (*p == '!') {
		negative = true;
		p++;
	}

	len = strlen(p);

	if (len && p[len - 1] == '/') {
		mustbedir = true;
		p[--len] = '\0';
	}

	if (negative && mustbedir && strcmp(p, "/*") == 0) {
		sc->full_cone = 0;
		return 0;
	}

	if (!negative && !mustbedir && strcmp(p, "/*") == 0) {
		sc->full_cone = 1;
		return 0;
	}

	if (len < 2 || *p != '/' || strstr(p, "**") != NULL ||
	    (!mustbedir && strcmp(p, "/*") != 0) ||
	    has_unescaped_glob(p))
		goto not_cone;

	if (len > 2 && strcmp(p + len - 2, "/*") == 0) {
		/* "!/dir/<star>/" turns a recursive folder into a parent */
		if (!negative)
			goto not_cone;

		if ((key = filter_pattern(sc, p)) == NULL)
			return -1;

		if (!git_sparse_checkout_countmap_contains(
			&sc->recursive, key))
			goto not_cone;

		if (git_hashset_str_add(&sc->parent, key) < 0 ||
		    recursive_remove_one(sc, key) < 0)
			return -1;

		return 0;
	}

	if (negative)
		goto not_cone;

	if ((key = filter_pattern(sc, p)) == NULL ||
	    recursive_add(sc, key) < 0)
		return -1;

	/* the folder was already added as a parent: the file is wrong */
	if (git_hashset_str_contains(&sc->parent, key))
		goto not_cone;

	return 0;

not_cone:
	git_trace(GIT_TRACE_INFO,
		"sparse-checkout: '%s%s%s' is not a cone mode pattern; "
		"ignoring the sparse-checkout file",
		negative ? "!" : "", p, mustbedir ? "/" : "");
	*is_cone = false;
	return 0;
}

/* git's `trim_trailing_spaces`: drop unescaped trailing spaces */
static void trim_trailing_spaces(char *buf)
{
	char *p, *last_space = NULL;

	for (p = buf; *p; p++) {
		if (*p == ' ') {
			if (!last_space)
				last_space = p;
			continue;
		}

		if (*p == '\\' && !*++p)
			return;

		last_space = NULL;
	}

	if (last_space)
		*last_space = '\0';
}

/* git's `add_patterns_from_buffer`; changes `contents` in place */
static int parse_patterns(
	bool *is_cone,
	git_sparse_checkout *sc,
	git_str *contents)
{
	char *scan = contents->ptr, *end = contents->ptr + contents->size;
	char *eol;
	int error;

	*is_cone = true;

	if (contents->size >= 3 && memcmp(scan, "\xef\xbb\xbf", 3) == 0)
		scan += 3;

	for (; scan < end && *is_cone; scan = eol + 1) {
		if ((eol = memchr(scan, '\n', end - scan)) == NULL)
			eol = end;

		if (eol == scan || *scan == '#')
			continue;

		*eol = '\0';

		if (eol[-1] == '\r')
			eol[-1] = '\0';

		trim_trailing_spaces(scan);

		if ((error = add_pattern(is_cone, sc, scan)) < 0)
			return error;
	}

	return 0;
}

static int is_enabled(bool *out, git_repository *repo)
{
	int sparse, cone, error;

	*out = false;

	if (git_repository_is_bare(repo))
		return 0;

	if ((error = git_repository__configmap_lookup(&sparse, repo,
			GIT_CONFIGMAP_SPARSECHECKOUT)) < 0 ||
	    (error = git_repository__configmap_lookup(&cone, repo,
			GIT_CONFIGMAP_SPARSECHECKOUTCONE)) < 0)
		return error;

	if (!sparse)
		return 0;

	if (!cone) {
		git_trace(GIT_TRACE_INFO, "sparse-checkout: non-cone mode "
			"is not supported; ignoring the sparse-checkout file");
		return 0;
	}

	*out = true;
	return 0;
}

int git_sparse_checkout__load(git_sparse_checkout **out, git_repository *repo)
{
	git_sparse_checkout *sc = NULL;
	git_str path = GIT_STR_INIT, contents = GIT_STR_INIT;
	bool enabled, is_cone;
	int ignore_case, error;

	GIT_ASSERT_ARG(out);
	GIT_ASSERT_ARG(repo);

	*out = NULL;

	if ((error = is_enabled(&enabled, repo)) < 0 || !enabled)
		goto done;

	/* the file is per worktree: $GIT_DIR, not the common dir */
	if ((error = git_repository__configmap_lookup(&ignore_case, repo,
			GIT_CONFIGMAP_IGNORECASE)) < 0 ||
	    (error = git_str_joinpath(&path, repo->gitdir,
			"info/" GIT_SPARSE_CHECKOUT_FILE)) < 0)
		goto done;

	if ((error = git_futils_readbuffer(&contents, path.ptr)) < 0) {
		if (error == GIT_ENOTFOUND) {
			git_error_clear();
			error = 0;
		}
		goto done;
	}

	sc = git__calloc(1, sizeof(git_sparse_checkout));
	GIT_ERROR_CHECK_ALLOC(sc);

	sc->ignore_case = (ignore_case != 0);

	if ((error = git_pool_init(&sc->pool, 1)) < 0 ||
	    (error = parse_patterns(&is_cone, sc, &contents)) < 0)
		goto done;

	if (is_cone) {
		*out = sc;
		sc = NULL;
	}

done:
	git_sparse_checkout__free(sc);
	git_str_dispose(&contents);
	git_str_dispose(&path);
	return error;
}

GIT_INLINE(bool) recursive_contains(
	const git_sparse_checkout *sc,
	const char *key)
{
	return git_sparse_checkout_countmap_contains(
		(git_sparse_checkout_countmap *)&sc->recursive, key);
}

bool git_sparse_checkout__includes(
	const git_sparse_checkout *sc,
	const char *path)
{
	git_str buf = GIT_STR_INIT;
	char *walk, *slash;
	size_t slash_pos;
	bool result = true;

	if (!sc || sc->full_cone)
		return true;

	/* on allocation failure, include the path (write it to disk) */
	if (git_str_putc(&buf, '/') < 0 || git_str_puts(&buf, path) < 0)
		goto done;

	if (sc->ignore_case)
		lowercase(buf.ptr);

	/* a folder is looked up as if it had a file in it */
	if (buf.size > 1 && buf.ptr[buf.size - 1] == '/') {
		slash_pos = buf.size - 1;

		if (git_str_putc(&buf, '-') < 0)
			goto done;
	} else {
		slash_pos = strrchr(buf.ptr, '/') - buf.ptr;
	}

	if (recursive_contains(sc, buf.ptr))
		goto done;

	/* every file in the root folder is included */
	if (slash_pos == 0)
		goto done;

	git_str_truncate(&buf, slash_pos);

	if (git_hashset_str_contains(
		(git_hashset_str *)&sc->parent, buf.ptr))
		goto done;

	/* is any folder above the path recursive? */
	walk = buf.ptr + (path[0] == '/' ? 1 : 0);

	while ((slash = strrchr(walk, '/')) != NULL) {
		if (recursive_contains(sc, walk))
			goto done;

		if (slash == walk)
			break;

		*slash = '\0';
	}

	result = false;

done:
	git_str_dispose(&buf);
	return result;
}

void git_sparse_checkout__free(git_sparse_checkout *sc)
{
	if (!sc)
		return;

	git_sparse_checkout_countmap_dispose(&sc->recursive);
	git_hashset_str_dispose(&sc->parent);
	git_pool_clear(&sc->pool);
	git__free(sc);
}

/*
 * Copyright (C) the libgit2 contributors. All rights reserved.
 *
 * This file is part of libgit2, distributed under the GNU GPL v2 with
 * a Linking Exception. For full terms see the included COPYING file.
 */
#ifndef INCLUDE_sparse_checkout_h__
#define INCLUDE_sparse_checkout_h__

#include "common.h"

#include "repository.h"

#define GIT_SPARSE_CHECKOUT_FILE "sparse-checkout"

/** Cone mode sparse checkout patterns, loaded from a repository. */
typedef struct git_sparse_checkout git_sparse_checkout;

/**
 * Load the cone mode sparse checkout patterns for a repository (or
 * worktree) from `$GIT_DIR/info/sparse-checkout`.
 *
 * `*out` is set to NULL, and 0 is returned, when sparse checkout is not
 * active: `core.sparseCheckout` is false, `core.sparseCheckoutCone` is
 * not true, the file does not exist, or the file does not contain cone
 * mode patterns (git falls back to non-cone matching then; libgit2
 * includes every path).
 */
extern int git_sparse_checkout__load(
	git_sparse_checkout **out,
	git_repository *repo);

/**
 * Whether `path` (relative to the workdir) is inside the sparse checkout
 * cone.  A trailing '/' means `path` is a directory.  Every path is
 * included when `sc` is NULL.
 */
extern bool git_sparse_checkout__includes(
	const git_sparse_checkout *sc,
	const char *path);

extern void git_sparse_checkout__free(git_sparse_checkout *sc);

#endif

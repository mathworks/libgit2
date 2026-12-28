#include "git2/repository.h"

/* the "sparse" fixture's cone is a/ and c/d/ */
#define CONE_WITHOUT_A "/*\n!/*/\n/c/\n!/c/*/\n/c/d/\n"
#define CONE_WITH_B "/*\n!/*/\n/a/\n/b/\n/c/\n!/c/*/\n/c/d/\n"

/* Writes the sparse-checkout file of the "sparse" sandbox. */
extern void set_cone(const char *patterns);

/* untracked files, also in untracked folders, and ignored files */
#define STATUS_ALL (GIT_STATUS_INCLUDE_UNTRACKED | \
	GIT_STATUS_RECURSE_UNTRACKED_DIRS | GIT_STATUS_INCLUDE_IGNORED)

/* Checks the number of status entries, with STATUS_ALL. */
extern void assert_status_count(git_repository *repo, size_t expected);

/*
 * Commits HEAD's tree without b/fileA.txt, and with the file `new_path`
 * unless it is NULL, to the branch `branch` unless it is NULL.  The
 * index isn't changed.
 */
extern void commit_replacing_skip_file(
	git_oid *out,
	git_repository *repo,
	const char *branch,
	const char *new_path);

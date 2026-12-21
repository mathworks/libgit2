#include "git2/index.h"
#include "git2/repository.h"

/*
 * Sets or clears the skip-worktree bit of the entry at `path`.  The
 * caller writes the index; the workdir file is not changed.
 */
extern void set_skip_worktree(git_index *index, const char *path, bool skip);

/*
 * Sets or clears the assume-unchanged bit of the entry at `path`.  The
 * caller writes the index.
 */
extern void set_assume_unchanged(
	git_index *index, const char *path, bool valid);

/*
 * Asserts that the entry at `path` in the repository's index on disk
 * has, or doesn't have, the assume-unchanged bit.
 */
extern void assert_repo_assume_unchanged_at(
	git_repository *repo,
	const char *path,
	bool valid,
	const char *file,
	const char *func,
	int line);

#define assert_repo_assume_unchanged(REPO, PATH, VALID) \
	assert_repo_assume_unchanged_at(REPO, PATH, VALID, \
		__FILE__, __func__, __LINE__)

/*
 * Sets the ctime of the entry at `path` to `seconds`.  The caller writes
 * the index.
 */
extern void set_index_entry_ctime(
	git_index *index, const char *path, int32_t seconds);

/* Sets the access and modification times of a file to `seconds`. */
extern void set_file_mtime(const char *path, time_t seconds);

/*
 * Asserts that the entry at `path` exists with the given id (when not
 * NULL), mode (when not 0) and skip-worktree bit.  This checks the index
 * in memory; `assert_repo_index_entry` rereads the repository's index
 * from disk first.
 */
extern void assert_index_entry_at(
	git_index *index,
	const char *path,
	const char *id,
	uint32_t mode,
	bool skip_worktree,
	const char *file,
	const char *func,
	int line);

extern void assert_repo_index_entry_at(
	git_repository *repo,
	const char *path,
	const char *id,
	uint32_t mode,
	bool skip_worktree,
	const char *file,
	const char *func,
	int line);

#define assert_index_entry(INDEX, PATH, ID, MODE, SKIP) \
	assert_index_entry_at(INDEX, PATH, ID, MODE, SKIP, \
		__FILE__, __func__, __LINE__)

#define assert_repo_index_entry(REPO, PATH, ID, MODE, SKIP) \
	assert_repo_index_entry_at(REPO, PATH, ID, MODE, SKIP, \
		__FILE__, __func__, __LINE__)

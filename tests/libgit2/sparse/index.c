#include "clar_libgit2.h"
#include "index/skip_worktree_helpers.h"
#include "sparse/sparse_helpers.h"

static git_repository *g_repo = NULL;
static git_index *g_index = NULL;

void test_sparse_index__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
	cl_git_pass(git_repository_index(&g_index, g_repo));
}

void test_sparse_index__cleanup(void)
{
	git_index_free(g_index);
	g_index = NULL;
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

#define FILEA_ID "7d799f3d4592c4c0ec72a1a7cf3e71111b40a46a"

#define assert_skip_worktree(PATH, ID, SKIP) \
	assert_index_entry(g_index, PATH, ID, GIT_FILEMODE_BLOB, SKIP)

void test_sparse_index__reset_mixed_sets_skip_worktree_of_new_entry(void)
{
	git_object *target;

	cl_git_pass(git_revparse_single(&target, g_repo, "add-out-of-cone"));
	cl_git_pass(git_reset(g_repo, target, GIT_RESET_MIXED, NULL));
	git_object_free(target);

	cl_git_pass(git_index_read(g_index, true));
	assert_skip_worktree("b/new.txt", NULL, true);
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("a/fileA.txt", NULL, false);
	assert_status_count(g_repo, 0);
}

static void reset_default(const char *spec, const char *path)
{
	git_object *target;
	char *paths[1];
	git_strarray pathspec;

	paths[0] = (char *)path;
	pathspec.strings = paths;
	pathspec.count = 1;

	cl_git_pass(git_revparse_single(&target, g_repo, spec));
	cl_git_pass(git_reset_default(g_repo, target, &pathspec));
	git_object_free(target);
	cl_git_pass(git_index_read(g_index, true));
}

void test_sparse_index__reset_default_keeps_skip_worktree(void)
{
	git_index_entry entry;
	git_oid other;

	cl_git_pass(git_blob_create_from_buffer(&other, g_repo, "other\n", 6));
	memcpy(&entry, git_index_get_bypath(g_index, "b/fileA.txt", 0),
		sizeof(entry));
	git_oid_cpy(&entry.id, &other);
	cl_git_pass(git_index_add(g_index, &entry));
	cl_git_pass(git_index_write(g_index));

	reset_default("HEAD", "b/fileA.txt");

	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
}

void test_sparse_index__reset_default_sets_skip_worktree_of_new_entry(void)
{
	reset_default("add-out-of-cone", "b/new.txt");

	assert_skip_worktree("b/new.txt", NULL, true);
}

/*
 * Reset (mixed) to a commit that replaces b/fileA.txt, outside the cone,
 * with `new_path`.
 */
static void reset_mixed_to_replaced_file(const char *new_path)
{
	git_commit *commit;
	git_oid id;

	commit_replacing_skip_file(&id, g_repo, NULL, new_path);
	cl_git_pass(git_commit_lookup(&commit, g_repo, &id));
	cl_git_pass(git_reset(g_repo, (git_object *)commit,
		GIT_RESET_MIXED, NULL));

	cl_git_pass(git_index_read(g_index, true));
	assert_skip_worktree(new_path, NULL, true);
	cl_assert(git_index_get_bypath(g_index, "b/fileA.txt", 0) == NULL);
	assert_status_count(g_repo, 0);

	git_commit_free(commit);
}

void test_sparse_index__reset_mixed_sets_skip_worktree_of_renamed_entry(void)
{
	reset_mixed_to_replaced_file("b/renamed.txt");
}

void test_sparse_index__reset_mixed_sets_skip_worktree_of_file_to_folder(void)
{
	reset_mixed_to_replaced_file("b/fileA.txt/x.txt");
}

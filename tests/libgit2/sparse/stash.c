#include "clar_libgit2.h"
#include "futils.h"
#include "index/skip_worktree_helpers.h"

static git_repository *g_repo = NULL;
static git_signature *g_stasher = NULL;

void test_sparse_stash__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
	cl_git_pass(git_signature_new(&g_stasher,
		"nulltoken", "emeric.fermas@gmail.com", 1323847743, 60));
}

void test_sparse_stash__cleanup(void)
{
	git_signature_free(g_stasher);
	g_stasher = NULL;
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

/*
 * Write b/fileA.txt, which is outside the cone, with `content`, clear its
 * bit and stash it.  As git does, the stash removes the file and sets the
 * bit again.
 */
static void stash_out_of_cone_change(const char *content)
{
	git_index *index;
	git_oid id;

	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/fileA.txt", content);
	cl_git_pass(git_repository_index(&index, g_repo));
	set_skip_worktree(index, "b/fileA.txt", false);
	cl_git_pass(git_index_write(index));
	git_index_free(index);

	cl_git_pass(git_stash_save(&id, g_repo, g_stasher, NULL,
		GIT_STASH_DEFAULT));

	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
	assert_repo_index_entry(g_repo, "b/fileA.txt", NULL,
		GIT_FILEMODE_BLOB, true);
}

/*
 * As git does, applying a stash writes a change to a skip-worktree file,
 * and clears its bit.
 */
void test_sparse_stash__apply_writes_skip_file_it_changes(void)
{
	unsigned int status;

	stash_out_of_cone_change("local\n");
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/b/fileA.txt");
	assert_repo_index_entry(g_repo, "b/fileA.txt", NULL,
		GIT_FILEMODE_BLOB, false);
	cl_git_pass(git_status_file(&status, g_repo, "b/fileA.txt"));
	cl_assert_equal_i(GIT_STATUS_WT_MODIFIED, status);
}

#define CONE_WITHOUT_A "/*\n!/*/\n/c/\n!/c/*/\n/c/d/\n"
#define CONE_WITH_B "/*\n!/*/\n/a/\n/b/\n/c/\n!/c/*/\n/c/d/\n"

/* Stash a change to fileA.txt (in the cone), then change the cone. */
static void stash_then_set_cone(const char *patterns)
{
	git_oid id;

	cl_git_rewritefile("sparse/fileA.txt", "local\n");
	cl_git_pass(git_stash_save(&id, g_repo, g_stasher, NULL,
		GIT_STASH_DEFAULT));
	cl_git_rewritefile("sparse/.git/info/sparse-checkout", patterns);
}

/* As git does, applying a stash writes the files now in the cone. */
void test_sparse_stash__apply_writes_files_now_in_cone(void)
{
	stash_then_set_cone(CONE_WITH_B);
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/fileA.txt");
	cl_assert(git_fs_path_exists("sparse/b/fileA.txt"));
	assert_repo_index_entry(g_repo, "b/fileA.txt", NULL,
		GIT_FILEMODE_BLOB, false);
}

/*
 * As git does, applying a stash removes the clean files now outside the
 * cone, and sets their bit.
 */
void test_sparse_stash__apply_removes_files_now_out_of_cone(void)
{
	stash_then_set_cone(CONE_WITHOUT_A);
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/fileA.txt");
	cl_assert(!git_fs_path_exists("sparse/a/fileA.txt"));
	assert_repo_index_entry(g_repo, "a/fileA.txt", NULL,
		GIT_FILEMODE_BLOB, true);
}

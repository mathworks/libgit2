#include "clar_libgit2.h"
#include "futils.h"
#include "index/skip_worktree_helpers.h"
#include "sparse/sparse_helpers.h"

#define assert_skip_worktree(PATH, SKIP) \
	assert_repo_index_entry(g_repo, PATH, NULL, GIT_FILEMODE_BLOB, SKIP)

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

/* write b/fileA.txt (outside the cone), clear its bit and stash it */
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
	assert_skip_worktree("b/fileA.txt", true);
}

void test_sparse_stash__apply_writes_skip_file_it_changes(void)
{
	unsigned int status;

	stash_out_of_cone_change("local\n");
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/b/fileA.txt");
	assert_skip_worktree("b/fileA.txt", false);
	cl_git_pass(git_status_file(&status, g_repo, "b/fileA.txt"));
	cl_assert_equal_i(GIT_STATUS_WORKDIR_MODIFIED, status);
}

static void stash_then_set_cone(const char *patterns)
{
	git_oid id;

	cl_git_rewritefile("sparse/fileA.txt", "local\n");
	cl_git_pass(git_stash_save(&id, g_repo, g_stasher, NULL,
		GIT_STASH_DEFAULT));
	set_cone(patterns);
}

/* stash apply changes only the files in the stash, not the cone */
void test_sparse_stash__apply_doesnt_write_files_now_in_cone(void)
{
	stash_then_set_cone(CONE_WITH_B);
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/fileA.txt");
	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
	assert_skip_worktree("b/fileA.txt", true);
}

void test_sparse_stash__apply_doesnt_remove_files_now_out_of_cone(void)
{
	stash_then_set_cone(CONE_WITHOUT_A);
	cl_git_pass(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("local\n", 0, "sparse/fileA.txt");
	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));
	assert_skip_worktree("a/fileA.txt", false);
}

void test_sparse_stash__failed_apply_changes_nothing(void)
{
	stash_then_set_cone(CONE_WITHOUT_A);
	cl_git_rewritefile("sparse/fileA.txt", "other\n");
	cl_git_fail(git_stash_apply(g_repo, 0, NULL));

	cl_assert_equal_file("other\n", 0, "sparse/fileA.txt");
	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));
	assert_skip_worktree("a/fileA.txt", false);
}

#include "clar_libgit2.h"
#include "futils.h"

static git_repository *g_repo = NULL;

void test_sparse_checkout__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
}

void test_sparse_checkout__cleanup(void)
{
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

static bool is_skip_worktree(const char *path)
{
	git_index *index;
	const git_index_entry *entry;
	bool result;

	cl_git_pass(git_repository_index(&index, g_repo));
	cl_git_pass(git_index_read(index, true));
	cl_assert((entry = git_index_get_bypath(index, path, 0)) != NULL);
	result = (entry->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE) != 0;
	git_index_free(index);
	return result;
}

static void assert_out_of_cone_files_untouched(void)
{
	git_status_list *list;

	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
	cl_assert(!git_fs_path_exists("sparse/b/d/fileA.txt"));
	cl_assert(is_skip_worktree("b/fileA.txt"));
	cl_assert(is_skip_worktree("b/d/fileA.txt"));
	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);
}

void test_sparse_checkout__force_does_not_recreate_skip_worktree_files(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	opts.checkout_strategy = GIT_CHECKOUT_FORCE;
	cl_git_pass(git_checkout_head(g_repo, &opts));

	assert_out_of_cone_files_untouched();
}

void test_sparse_checkout__reset_hard_does_not_recreate_skip_worktree_files(void)
{
	git_object *head;

	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	cl_git_pass(git_reset(g_repo, head, GIT_RESET_HARD, NULL));
	git_object_free(head);

	assert_out_of_cone_files_untouched();
}

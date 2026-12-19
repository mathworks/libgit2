#include "clar_libgit2.h"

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

static bool is_skip_worktree(const char *path)
{
	const git_index_entry *entry;

	cl_assert((entry = git_index_get_bypath(g_index, path, 0)) != NULL);
	return (entry->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE) != 0;
}

static void read_head_tree(void)
{
	git_object *tree;

	cl_git_pass(git_revparse_single(&tree, g_repo, "HEAD^{tree}"));
	cl_git_pass(git_index_read_tree(g_index, (git_tree *)tree));
	git_object_free(tree);
}

void test_sparse_index__read_tree_keeps_skip_worktree(void)
{
	cl_assert(is_skip_worktree("b/fileA.txt"));
	cl_assert(!is_skip_worktree("a/fileA.txt"));

	read_head_tree();

	cl_assert(is_skip_worktree("b/fileA.txt"));
	cl_assert(is_skip_worktree("b/d/fileA.txt"));
	cl_assert(!is_skip_worktree("a/fileA.txt"));
}

void test_sparse_index__read_tree_keeps_skip_worktree_of_changed_entry(void)
{
	git_index_entry entry;
	git_oid other;

	/* git keeps the bit even when the tree has other content */
	cl_git_pass(git_blob_create_from_buffer(&other, g_repo, "other\n", 6));
	memcpy(&entry, git_index_get_bypath(g_index, "b/fileA.txt", 0),
		sizeof(entry));
	git_oid_cpy(&entry.id, &other);
	cl_git_pass(git_index_add(g_index, &entry));
	cl_assert(is_skip_worktree("b/fileA.txt"));

	read_head_tree();

	cl_assert(is_skip_worktree("b/fileA.txt"));
}

void test_sparse_index__reset_mixed_keeps_skip_worktree(void)
{
	git_object *head;
	git_status_list *list;

	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	cl_git_pass(git_reset(g_repo, head, GIT_RESET_MIXED, NULL));
	git_object_free(head);

	cl_git_pass(git_index_read(g_index, true));
	cl_assert(is_skip_worktree("b/fileA.txt"));
	cl_assert(is_skip_worktree("b/d/fileA.txt"));

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);
}

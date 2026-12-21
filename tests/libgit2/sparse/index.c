#include "clar_libgit2.h"
#include "index/skip_worktree_helpers.h"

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
#define D_FILEA_ID "86e5edc6612366127e2e3a7413e0595db10034b3"

#define assert_skip_worktree(PATH, ID, SKIP) \
	assert_index_entry(g_index, PATH, ID, GIT_FILEMODE_BLOB, SKIP)

static void read_head_tree(void)
{
	git_object *tree;

	cl_git_pass(git_revparse_single(&tree, g_repo, "HEAD^{tree}"));
	cl_git_pass(git_index_read_tree(g_index, (git_tree *)tree));
	git_object_free(tree);
}

void test_sparse_index__read_tree_keeps_skip_worktree(void)
{
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("a/fileA.txt", NULL, false);

	read_head_tree();

	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("b/d/fileA.txt", D_FILEA_ID, true);
	assert_skip_worktree("a/fileA.txt", NULL, false);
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
	cl_assert_equal_oid(&other,
		&git_index_get_bypath(g_index, "b/fileA.txt", 0)->id);

	read_head_tree();

	/* the tree's id replaces the staged one */
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
}

void test_sparse_index__reset_mixed_keeps_skip_worktree(void)
{
	git_object *head;
	git_status_list *list;

	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	cl_git_pass(git_reset(g_repo, head, GIT_RESET_MIXED, NULL));
	git_object_free(head);

	cl_git_pass(git_index_read(g_index, true));
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("b/d/fileA.txt", D_FILEA_ID, true);

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);
}

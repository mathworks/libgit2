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

/*
 * As git does, "reset --mixed" gives the bit to a new entry outside the
 * cone.
 */
void test_sparse_index__reset_mixed_sets_skip_worktree_of_new_entry(void)
{
	git_object *target;
	git_status_list *list;

	cl_git_pass(git_revparse_single(&target, g_repo, "add-out-of-cone"));
	cl_git_pass(git_reset(g_repo, target, GIT_RESET_MIXED, NULL));
	git_object_free(target);

	cl_git_pass(git_index_read(g_index, true));
	assert_skip_worktree("b/new.txt", NULL, true);
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("a/fileA.txt", NULL, false);

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);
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

/* As git does, "reset -- <path>" keeps the bit of an existing entry. */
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

/*
 * As git does, "reset <commit> -- <path>" gives the bit to a new entry
 * outside the cone.
 */
void test_sparse_index__reset_default_sets_skip_worktree_of_new_entry(void)
{
	reset_default("add-out-of-cone", "b/new.txt");

	assert_skip_worktree("b/new.txt", NULL, true);
}

/*
 * Reset (mixed) to a commit that replaces b/fileA.txt, outside the cone,
 * with `new_path`.  As git does, the new entry gets the bit, and status
 * shows nothing deleted.
 */
static void reset_mixed_to_replaced_file(const char *new_path)
{
	git_index_entry entry = {{ 0 }};
	git_object *head;
	git_commit *commit;
	git_tree *tree;
	git_signature *sig;
	git_oid tree_id, id;
	git_status_list *list;

	cl_git_pass(git_index_remove_bypath(g_index, "b/fileA.txt"));
	entry.path = new_path;
	entry.mode = GIT_FILEMODE_BLOB;
	cl_git_pass(git_index_add_from_buffer(g_index, &entry, "x\n", 2));
	cl_git_pass(git_index_write_tree(&tree_id, g_index));
	cl_git_pass(git_index_read(g_index, true));

	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	cl_git_pass(git_tree_lookup(&tree, g_repo, &tree_id));
	cl_git_pass(git_signature_now(&sig, "test", "test@example.com"));
	cl_git_pass(git_commit_create_v(&id, g_repo, NULL, sig, sig, NULL,
		"replace", tree, 1, (git_commit *)head));
	cl_git_pass(git_commit_lookup(&commit, g_repo, &id));
	cl_git_pass(git_reset(g_repo, (git_object *)commit,
		GIT_RESET_MIXED, NULL));

	cl_git_pass(git_index_read(g_index, true));
	assert_skip_worktree(new_path, NULL, true);
	cl_assert(git_index_get_bypath(g_index, "b/fileA.txt", 0) == NULL);

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);

	git_commit_free(commit);
	git_signature_free(sig);
	git_tree_free(tree);
	git_object_free(head);
}

void test_sparse_index__reset_mixed_sets_skip_worktree_of_renamed_entry(void)
{
	reset_mixed_to_replaced_file("b/renamed.txt");
}

void test_sparse_index__reset_mixed_sets_skip_worktree_of_file_to_folder(void)
{
	reset_mixed_to_replaced_file("b/fileA.txt/x.txt");
}

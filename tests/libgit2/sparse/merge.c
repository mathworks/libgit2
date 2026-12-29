#include "clar_libgit2.h"
#include "futils.h"
#include "index/skip_worktree_helpers.h"

static git_repository *g_repo = NULL;

#define CHANGED_FILEA_ID "5ea2ed416fbd4a4cbe227b75fe255dd7fa6bd4d6"

void test_sparse_merge__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
}

void test_sparse_merge__cleanup(void)
{
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

static void merge_branch(const char *name)
{
	git_reference *ref;
	git_annotated_commit *their_head;

	cl_git_pass(git_reference_dwim(&ref, g_repo, name));
	cl_git_pass(git_annotated_commit_from_ref(&their_head, g_repo, ref));
	cl_git_pass(git_merge(g_repo,
		(const git_annotated_commit **)&their_head, 1, NULL, NULL));

	git_annotated_commit_free(their_head);
	git_reference_free(ref);
}

static void assert_skip_entry(const char *path, const char *id)
{
	git_index *index;
	const git_index_entry *entry;
	git_oid oid;

	cl_git_pass(git_oid_from_string(&oid, id, GIT_OID_SHA1));
	cl_git_pass(git_repository_index(&index, g_repo));
	cl_git_pass(git_index_read(index, true));
	cl_assert((entry = git_index_get_bypath(index, path, 0)) != NULL);
	cl_assert_equal_oid(&oid, &entry->id);
	cl_assert(entry->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE);
	git_index_free(index);
}

void test_sparse_merge__out_of_cone_change_is_not_written(void)
{
	merge_branch("change-out-of-cone");

	assert_skip_entry("b/fileA.txt", CHANGED_FILEA_ID);
	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
}

void test_sparse_merge__out_of_cone_modified_file_is_not_checked(void)
{
	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/fileA.txt", "local\n");

	merge_branch("change-out-of-cone");

	assert_skip_entry("b/fileA.txt", CHANGED_FILEA_ID);
	cl_assert_equal_file("local\n", 0, "sparse/b/fileA.txt");
}

/* a change in the cone that the merge doesn't touch isn't a conflict */
void test_sparse_merge__out_of_cone_change_ignores_other_changes(void)
{
	cl_git_rewritefile("sparse/a/fileA.txt", "local\n");

	merge_branch("change-out-of-cone");

	assert_skip_entry("b/fileA.txt", CHANGED_FILEA_ID);
	cl_assert_equal_file("local\n", 0, "sparse/a/fileA.txt");
}

/* a changed file outside the cone without the bit is still checked */
void test_sparse_merge__out_of_cone_changed_file_without_bit_conflicts(void)
{
	git_reference *ref;
	git_annotated_commit *their_head;
	git_index *index;

	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/fileA.txt", "local\n");
	cl_git_pass(git_repository_index(&index, g_repo));
	set_skip_worktree(index, "b/fileA.txt", false);
	cl_git_pass(git_index_write(index));
	git_index_free(index);

	cl_git_pass(git_reference_dwim(&ref, g_repo, "change-out-of-cone"));
	cl_git_pass(git_annotated_commit_from_ref(&their_head, g_repo, ref));
	cl_git_fail_with(GIT_ECONFLICT, git_merge(g_repo,
		(const git_annotated_commit **)&their_head, 1, NULL, NULL));
	cl_assert_equal_file("local\n", 0, "sparse/b/fileA.txt");

	git_annotated_commit_free(their_head);
	git_reference_free(ref);
}

#define NEW_ID "3e757656cf36eca53338e520d134963a44f793f8"

void test_sparse_merge__out_of_cone_untracked_file_is_kept(void)
{
	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/new.txt", "untracked\n");

	merge_branch("add-out-of-cone");

	assert_skip_entry("b/new.txt", NEW_ID);
	cl_assert_equal_file("untracked\n", 0, "sparse/b/new.txt");
}

void test_sparse_merge__out_of_cone_untracked_folder_is_kept(void)
{
	cl_git_pass(git_futils_mkdir_r("sparse/b/new.txt", 0777));
	cl_git_mkfile("sparse/b/new.txt/u.txt", "untracked\n");

	merge_branch("add-out-of-cone");

	assert_skip_entry("b/new.txt", NEW_ID);
	cl_assert_equal_file("untracked\n", 0, "sparse/b/new.txt/u.txt");
}

#define CONFLICT_FILEA_ID "9b1719f5cf069568785080a0bbabbe7c377e22ae"

/* the workdir gets our side, as the file is binary */
void test_sparse_merge__out_of_cone_conflict_is_written(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
	git_object *target;
	git_index *index;
	const git_index_entry *ancestor, *ours, *theirs;

	cl_git_pass(git_revparse_single(&target, g_repo, "change-out-of-cone"));
	opts.checkout_strategy = GIT_CHECKOUT_SAFE;
	cl_git_pass(git_checkout_tree(g_repo, target, &opts));
	cl_git_pass(git_repository_set_head(g_repo,
		"refs/heads/change-out-of-cone"));
	git_object_free(target);

	merge_branch("conflict-out-of-cone");

	cl_assert_equal_file("changed\n", 0, "sparse/b/fileA.txt");
	cl_git_pass(git_repository_index(&index, g_repo));
	cl_git_pass(git_index_conflict_get(&ancestor, &ours, &theirs,
		index, "b/fileA.txt"));
	cl_assert_equal_s(CHANGED_FILEA_ID, git_oid_tostr_s(&ours->id));
	cl_assert_equal_s(CONFLICT_FILEA_ID, git_oid_tostr_s(&theirs->id));
	cl_assert(!(ours->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE));
	cl_assert(!(theirs->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE));
	git_index_free(index);
}

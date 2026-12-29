#include "clar_libgit2.h"
#include "futils.h"
#include "index/skip_worktree_helpers.h"
#include "sparse/sparse_helpers.h"

#define FILEA_ID "7d799f3d4592c4c0ec72a1a7cf3e71111b40a46a"
#define D_FILEA_ID "86e5edc6612366127e2e3a7413e0595db10034b3"

#define assert_skip_worktree(PATH, ID, SKIP) \
	assert_repo_index_entry(g_repo, PATH, ID, GIT_FILEMODE_BLOB, SKIP)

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

static void assert_out_of_cone_files_untouched(void)
{
	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
	cl_assert(!git_fs_path_exists("sparse/b/d/fileA.txt"));
	assert_skip_worktree("b/fileA.txt", FILEA_ID, true);
	assert_skip_worktree("b/d/fileA.txt", D_FILEA_ID, true);
	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));
	assert_status_count(g_repo, 0);
}

static void force_checkout_head(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	opts.checkout_strategy = GIT_CHECKOUT_FORCE;
	cl_git_pass(git_checkout_head(g_repo, &opts));
}

static void safe_checkout_head(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	opts.checkout_strategy = GIT_CHECKOUT_SAFE;
	cl_git_pass(git_checkout_head(g_repo, &opts));
}

static unsigned int status_of(const char *path)
{
	unsigned int status;

	cl_git_pass(git_status_file(&status, g_repo, path));
	return status;
}

void test_sparse_checkout__narrowing_removes_clean_files(void)
{
	set_cone(CONE_WITHOUT_A);
	force_checkout_head();

	cl_assert(!git_fs_path_exists("sparse/a/fileA.txt"));
	cl_assert(!git_fs_path_exists("sparse/a/fileB.txt"));
	cl_assert(!git_fs_path_exists("sparse/a"));
	assert_skip_worktree("a/fileA.txt", NULL, true);
	assert_skip_worktree("a/fileB.txt", NULL, true);

	cl_assert(git_fs_path_exists("sparse/c/d/fileA.txt"));
	assert_skip_worktree("c/d/fileA.txt", NULL, false);
	assert_skip_worktree("b/fileA.txt", NULL, true);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__narrowing_removes_folder_of_deleted_files(void)
{
	cl_must_pass(p_unlink("sparse/a/fileA.txt"));
	cl_must_pass(p_unlink("sparse/a/fileB.txt"));
	set_cone(CONE_WITHOUT_A);
	safe_checkout_head();

	cl_assert(!git_fs_path_exists("sparse/a"));
	assert_skip_worktree("a/fileA.txt", NULL, true);
	assert_skip_worktree("a/fileB.txt", NULL, true);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__narrowing_keeps_modified_files(void)
{
	cl_git_rewritefile("sparse/a/fileA.txt", "local\n");
	set_cone(CONE_WITHOUT_A);
	safe_checkout_head();

	cl_assert_equal_file("local\n", 0, "sparse/a/fileA.txt");
	assert_skip_worktree("a/fileA.txt", NULL, false);
	cl_assert_equal_i(GIT_STATUS_WORKDIR_MODIFIED, status_of("a/fileA.txt"));

	cl_assert(!git_fs_path_exists("sparse/a/fileB.txt"));
	assert_skip_worktree("a/fileB.txt", NULL, true);
}

void test_sparse_checkout__force_narrowing_removes_modified_files(void)
{
	cl_git_rewritefile("sparse/a/fileA.txt", "local\n");
	set_cone(CONE_WITHOUT_A);

	force_checkout_head();

	cl_assert(!git_fs_path_exists("sparse/a"));
	assert_skip_worktree("a/fileA.txt", NULL, true);
	assert_skip_worktree("a/fileB.txt", NULL, true);
}

void test_sparse_checkout__widening_writes_files(void)
{
	set_cone(CONE_WITH_B);
	force_checkout_head();

	cl_assert(git_fs_path_exists("sparse/b/fileA.txt"));
	cl_assert(git_fs_path_exists("sparse/b/d/fileA.txt"));
	assert_skip_worktree("b/fileA.txt", NULL, false);
	assert_skip_worktree("b/d/fileA.txt", NULL, false);
	assert_status_count(g_repo, 0);
}

#define A_FILEA_ID "0269f9c363ca61eafe80a18381857f645b1a0e47"

/*
 * Set the bit on a/fileA.txt, inside the cone, and give the file stat
 * data that doesn't match the index.  A NULL `content` keeps the content.
 */
static void skip_in_cone_file(const char *content)
{
	git_index *index;

	if (content != NULL)
		cl_git_rewritefile("sparse/a/fileA.txt", content);
	set_file_mtime("sparse/a/fileA.txt", 1000000000);

	cl_git_pass(git_repository_index(&index, g_repo));
	set_skip_worktree(index, "a/fileA.txt", true);
	cl_git_pass(git_index_write(index));
	git_index_free(index);
}

static void assert_in_cone_file_restored(void)
{
	assert_skip_worktree("a/fileA.txt", A_FILEA_ID, false);
	cl_assert_equal_i(GIT_STATUS_CURRENT, status_of("a/fileA.txt"));
}

void test_sparse_checkout__force_overwrites_modified_skip_file_in_cone(void)
{
	skip_in_cone_file("local\n");
	force_checkout_head();
	assert_in_cone_file_restored();
}

void test_sparse_checkout__reset_hard_overwrites_modified_skip_file_in_cone(void)
{
	skip_in_cone_file("local\n");
	reset_hard_to(g_repo, "HEAD");
	assert_in_cone_file_restored();
}

void test_sparse_checkout__force_clears_bit_of_skip_file_in_cone(void)
{
	skip_in_cone_file(NULL);
	force_checkout_head();
	assert_in_cone_file_restored();
}

void test_sparse_checkout__reset_hard_clears_bit_of_skip_file_in_cone(void)
{
	skip_in_cone_file(NULL);
	reset_hard_to(g_repo, "HEAD");
	assert_in_cone_file_restored();
}

static void safe_checkout_index(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	opts.checkout_strategy = GIT_CHECKOUT_SAFE;
	cl_git_pass(git_checkout_index(g_repo, NULL, &opts));
}

void test_sparse_checkout__safe_keeps_skip_file_in_cone_and_clears_bit(void)
{
	skip_in_cone_file(NULL);
	safe_checkout_head();
	assert_in_cone_file_restored();
}

void test_sparse_checkout__safe_keeps_modified_skip_file_in_cone(void)
{
	skip_in_cone_file("local\n");
	safe_checkout_head();

	cl_assert_equal_file("local\n", 0, "sparse/a/fileA.txt");
	assert_skip_worktree("a/fileA.txt", A_FILEA_ID, false);
	cl_assert_equal_i(GIT_STATUS_WORKDIR_MODIFIED, status_of("a/fileA.txt"));
}

void test_sparse_checkout__index_checkout_clears_bit_of_skip_file_in_cone(void)
{
	skip_in_cone_file("local\n");
	safe_checkout_index();

	cl_assert_equal_file("local\n", 0, "sparse/a/fileA.txt");
	assert_skip_worktree("a/fileA.txt", A_FILEA_ID, false);
}

static void checkout_branch(const char *name, unsigned int strategy)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
	git_object *target;
	git_str ref = GIT_STR_INIT;

	cl_git_pass(git_str_printf(&ref, "refs/heads/%s", name));
	cl_git_pass(git_revparse_single(&target, g_repo, ref.ptr));
	opts.checkout_strategy = strategy;
	cl_git_pass(git_checkout_tree(g_repo, target, &opts));
	cl_git_pass(git_repository_set_head(g_repo, ref.ptr));
	git_object_free(target);
	git_str_dispose(&ref);
}

static void safe_checkout_branch(const char *name)
{
	checkout_branch(name, GIT_CHECKOUT_SAFE);
}

void test_sparse_checkout__new_skip_file_keeps_file_in_the_way(void)
{
	git_status *list;
	const git_status_entry *entry;

	cl_git_mkfile("sparse/b", "blocker\n");
	safe_checkout_branch("add-out-of-cone");

	cl_assert_equal_file("blocker\n", 0, "sparse/b");
	assert_skip_worktree("b/new.txt", NULL, true);

	cl_git_pass(git_status_workdir(&list, g_repo, NULL));
	cl_assert_equal_sz(1, git_status_entrycount(list));
	entry = git_status_byindex(list, 0);
	cl_assert_equal_i(GIT_STATUS_WORKDIR_NEW, entry->status);
	cl_assert_equal_s("b", entry->index_to_workdir->new_file.path);
	git_status_free(list);
}

void test_sparse_checkout__narrowing_keeps_file_in_place_of_folder(void)
{
	cl_git_pass(git_futils_rmdir_r("sparse/a", NULL, GIT_RMDIR_REMOVE_FILES));
	cl_git_mkfile("sparse/a", "blocker\n");
	set_cone(CONE_WITHOUT_A);
	safe_checkout_head();

	cl_assert_equal_file("blocker\n", 0, "sparse/a");
	assert_skip_worktree("a/fileA.txt", NULL, false);
	assert_skip_worktree("a/fileB.txt", NULL, false);
	cl_assert_equal_i(GIT_STATUS_WORKDIR_DELETED, status_of("a/fileA.txt"));
}

void test_sparse_checkout__force_narrowing_keeps_file_in_place_of_folder(void)
{
	cl_git_pass(git_futils_rmdir_r("sparse/a", NULL, GIT_RMDIR_REMOVE_FILES));
	cl_git_mkfile("sparse/a", "blocker\n");
	set_cone(CONE_WITHOUT_A);
	force_checkout_head();

	cl_assert_equal_file("blocker\n", 0, "sparse/a");
	assert_skip_worktree("a/fileA.txt", NULL, true);
	assert_skip_worktree("a/fileB.txt", NULL, true);
}

static void checkout_deleting_present_skip_file(
	const char *content, unsigned int strategy)
{
	git_index *index;

	safe_checkout_branch("add-out-of-cone");

	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/new.txt", "new\n");
	cl_git_pass(git_repository_index(&index, g_repo));
	cl_git_pass(git_index_add_bypath(index, "b/new.txt"));
	set_skip_worktree(index, "b/new.txt", true);
	cl_git_pass(git_index_write(index));
	git_index_free(index);
	cl_git_mkfile("sparse/b/new.txt", content);

	checkout_branch("main", strategy);
}

void test_sparse_checkout__removes_clean_skip_file_deleted_by_target(void)
{
	checkout_deleting_present_skip_file("new\n", GIT_CHECKOUT_SAFE);

	cl_assert(!git_fs_path_exists("sparse/b/new.txt"));
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__removes_modified_skip_file_deleted_by_target(void)
{
	checkout_deleting_present_skip_file("local\n", GIT_CHECKOUT_SAFE);

	cl_assert(!git_fs_path_exists("sparse/b/new.txt"));
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__force_keeps_skip_file_deleted_by_target(void)
{
	checkout_deleting_present_skip_file("new\n", GIT_CHECKOUT_FORCE);

	cl_assert_equal_file("new\n", 0, "sparse/b/new.txt");
	cl_assert_equal_i(GIT_STATUS_WORKDIR_NEW, status_of("b/new.txt"));
}

void test_sparse_checkout__writes_changed_missing_skip_file_now_in_cone(void)
{
	set_cone(CONE_WITH_B);
	safe_checkout_branch("change-out-of-cone");

	cl_assert(git_fs_path_exists("sparse/b/fileA.txt"));
	assert_skip_worktree("b/fileA.txt", NULL, false);
	cl_assert_equal_i(GIT_STATUS_CURRENT, status_of("b/fileA.txt"));
}

static void checkout_adding_untracked_file(unsigned int strategy)
{
	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/new.txt", "untracked\n");

	checkout_branch("add-out-of-cone", strategy);

	cl_assert_equal_file("untracked\n", 0, "sparse/b/new.txt");
	assert_skip_worktree("b/new.txt", NULL, true);
}

void test_sparse_checkout__keeps_untracked_file_added_by_target(void)
{
	checkout_adding_untracked_file(GIT_CHECKOUT_SAFE);
}

void test_sparse_checkout__force_keeps_untracked_file_added_by_target(void)
{
	checkout_adding_untracked_file(GIT_CHECKOUT_FORCE);
}

static void checkout_adding_untracked_folder(unsigned int strategy)
{
	cl_git_pass(git_futils_mkdir_r("sparse/b/new.txt", 0777));
	cl_git_mkfile("sparse/b/new.txt/u.txt", "untracked\n");

	checkout_branch("add-out-of-cone", strategy);

	cl_assert_equal_file("untracked\n", 0, "sparse/b/new.txt/u.txt");
	assert_skip_worktree("b/new.txt", NULL, true);
}

void test_sparse_checkout__keeps_untracked_folder_added_by_target(void)
{
	checkout_adding_untracked_folder(GIT_CHECKOUT_SAFE);
}

void test_sparse_checkout__force_keeps_untracked_folder_added_by_target(void)
{
	checkout_adding_untracked_folder(GIT_CHECKOUT_FORCE);
}

static void write_head_content(const char *path)
{
	git_object *blob;
	git_str spec = GIT_STR_INIT, file = GIT_STR_INIT;

	cl_git_pass(git_str_printf(&spec, "HEAD:%s", path));
	cl_git_pass(git_str_joinpath(&file, "sparse", path));
	cl_git_pass(git_revparse_single(&blob, g_repo, spec.ptr));
	cl_git_write2file(file.ptr, git_blob_rawcontent((git_blob *)blob),
		(size_t)git_blob_rawsize((git_blob *)blob),
		O_WRONLY | O_CREAT | O_TRUNC, 0644);
	git_object_free(blob);
	git_str_dispose(&file);
	git_str_dispose(&spec);
}

/* a NULL `content` writes HEAD's content */
static void checkout_to_dir_over_skip_file(const char *content)
{
	git_oid id;

	commit_replacing_skip_file(&id, g_repo, "to-dir", "b/fileA.txt/x.txt");
	cl_must_pass(p_mkdir("sparse/b", 0777));
	if (content == NULL)
		write_head_content("b/fileA.txt");
	else
		cl_git_mkfile("sparse/b/fileA.txt", content);

	safe_checkout_branch("to-dir");

	cl_assert(!git_fs_path_exists("sparse/b/fileA.txt"));
	assert_skip_worktree("b/fileA.txt/x.txt", NULL, true);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__to_dir_removes_clean_skip_file(void)
{
	checkout_to_dir_over_skip_file(NULL);
}

void test_sparse_checkout__to_dir_removes_modified_skip_file(void)
{
	checkout_to_dir_over_skip_file("local\n");
}

/* b/fileA.txt has the bit and is missing; b is an empty folder */
static void checkout_deleting_missing_skip_file(unsigned int strategy)
{
	git_oid id;

	commit_replacing_skip_file(&id, g_repo, "delete-out-of-cone", NULL);
	cl_must_pass(p_mkdir("sparse/b", 0777));

	checkout_branch("delete-out-of-cone", strategy);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__delete_removes_empty_folder_of_missing_file(void)
{
	checkout_deleting_missing_skip_file(GIT_CHECKOUT_SAFE);
	cl_assert(!git_fs_path_exists("sparse/b"));
}

void test_sparse_checkout__force_delete_keeps_empty_folder_of_missing_file(void)
{
	checkout_deleting_missing_skip_file(GIT_CHECKOUT_FORCE);
	cl_assert(git_fs_path_isdir("sparse/b"));
}

/*
 * Stage "staged\n" in a/fileA.txt, with HEAD's content in the workdir
 * when `head_content` is true, then narrow the cone so the file is
 * outside it.
 */
static void narrow_with_staged_file(bool head_content, bool force)
{
	git_index *index;

	cl_git_rewritefile("sparse/a/fileA.txt", "staged\n");
	cl_git_pass(git_repository_index(&index, g_repo));
	cl_git_pass(git_index_add_bypath(index, "a/fileA.txt"));
	cl_git_pass(git_index_write(index));
	git_index_free(index);
	if (head_content)
		write_head_content("a/fileA.txt");

	set_cone(CONE_WITHOUT_A);
	if (force)
		force_checkout_head();
	else
		safe_checkout_head();
}

#define STAGED_ID "19d9cc8584ac2c7dcf57d2680375e80f099dc481"

void test_sparse_checkout__narrowing_removes_file_matching_index(void)
{
	narrow_with_staged_file(false, false);

	cl_assert(!git_fs_path_exists("sparse/a/fileA.txt"));
	assert_skip_worktree("a/fileA.txt", STAGED_ID, true);
}

void test_sparse_checkout__narrowing_keeps_file_matching_head(void)
{
	narrow_with_staged_file(true, false);

	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));
	assert_skip_worktree("a/fileA.txt", STAGED_ID, false);
}

void test_sparse_checkout__force_narrowing_drops_staged_change(void)
{
	narrow_with_staged_file(false, true);

	cl_assert(!git_fs_path_exists("sparse/a/fileA.txt"));
	assert_skip_worktree("a/fileA.txt", A_FILEA_ID, true);
}

void test_sparse_checkout__new_file_outside_cone_is_not_written(void)
{
	safe_checkout_branch("add-out-of-cone");

	cl_assert(!git_fs_path_exists("sparse/b"));
	assert_skip_worktree("b/new.txt", NULL, true);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__reset_hard_widening_writes_files(void)
{
	set_cone(CONE_WITH_B);
	reset_hard_to(g_repo, "HEAD");

	cl_assert(git_fs_path_exists("sparse/b/fileA.txt"));
	cl_assert(git_fs_path_exists("sparse/b/d/fileA.txt"));
	assert_skip_worktree("b/fileA.txt", NULL, false);
	assert_skip_worktree("b/d/fileA.txt", NULL, false);
	assert_status_count(g_repo, 0);
}

static void force_checkout_with_sparse_off(const char *config)
{
	cl_git_rewritefile("sparse/.git/config.worktree", config);
	set_cone(CONE_WITHOUT_A);
	force_checkout_head();

	assert_out_of_cone_files_untouched();
	cl_assert(git_fs_path_exists("sparse/a/fileB.txt"));
	assert_skip_worktree("a/fileA.txt", NULL, false);
}

void test_sparse_checkout__sparse_off_does_not_apply_cone(void)
{
	force_checkout_with_sparse_off(
		"[core]\n\tsparseCheckout = false\n"
		"\tsparseCheckoutCone = true\n");
}

void test_sparse_checkout__cone_off_does_not_apply_cone(void)
{
	force_checkout_with_sparse_off(
		"[core]\n\tsparseCheckout = true\n"
		"\tsparseCheckoutCone = false\n");
}

/*
 * git's "checkout-index --prefix" skips the files outside the cone (see
 * known_differences.md).
 */
void test_sparse_checkout__target_directory_writes_all_files(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;
	git_str dir = GIT_STR_INIT, path = GIT_STR_INIT;
	const char *files[] = {
		"a/fileA.txt", "b/fileA.txt", "b/d/fileA.txt", "c/d/fileA.txt"
	};
	size_t i;

	/* a relative target_directory fails on a file in a folder */
	cl_git_pass(git_str_joinpath(&dir, clar_sandbox_path(), "export"));
	opts.checkout_strategy = GIT_CHECKOUT_FORCE;
	opts.target_directory = dir.ptr;
	cl_git_pass(git_checkout_head(g_repo, &opts));

	for (i = 0; i < ARRAY_SIZE(files); i++) {
		cl_git_pass(git_str_joinpath(&path, dir.ptr, files[i]));
		cl_assert(git_fs_path_exists(path.ptr));
	}
	assert_out_of_cone_files_untouched();

	cl_git_pass(git_futils_rmdir_r(dir.ptr, NULL, GIT_RMDIR_REMOVE_FILES));
	git_str_dispose(&path);
	git_str_dispose(&dir);
}

static void narrow_with_update_only(unsigned int strategy)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	set_cone(CONE_WITHOUT_A);
	opts.checkout_strategy = strategy | GIT_CHECKOUT_UPDATE_ONLY;
	cl_git_pass(git_checkout_head(g_repo, &opts));

	cl_assert(git_fs_path_exists("sparse/a/fileA.txt"));
	cl_assert(git_fs_path_exists("sparse/a/fileB.txt"));
	assert_skip_worktree("a/fileA.txt", A_FILEA_ID, false);
	assert_status_count(g_repo, 0);
}

void test_sparse_checkout__update_only_keeps_files(void)
{
	narrow_with_update_only(GIT_CHECKOUT_SAFE);
}

void test_sparse_checkout__force_update_only_keeps_files(void)
{
	cl_git_rewritefile("sparse/a/fileA.txt", "local\n");
	narrow_with_update_only(GIT_CHECKOUT_FORCE);
}

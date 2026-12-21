#include "clar_libgit2.h"
#include "git2/merge.h"
#include "merge.h"
#include "index.h"
#include "../merge_helpers.h"
#include "index/skip_worktree_helpers.h"
#include "posix.h"

#define TEST_REPO_PATH "merge-resolve"
#define MERGE_BRANCH_OID "7cb63eed597130ba4abb87b3e544b85021905520"

#define AUTOMERGEABLE_MERGED_FILE \
	"this file is changed in master\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is automergeable\n" \
	"this file is changed in branch\n"

#define CHANGED_IN_BRANCH_FILE \
	"changed in branch\n"

static git_repository *repo;
static git_index *repo_index;

static char *unaffected[][4] = {
	{ "added-in-master.txt", NULL },
	{ "changed-in-master.txt", NULL },
	{ "unchanged.txt", NULL },
	{ "added-in-master.txt", "changed-in-master.txt", NULL },
	{ "added-in-master.txt", "unchanged.txt", NULL },
	{ "changed-in-master.txt", "unchanged.txt", NULL },
	{ "added-in-master.txt", "changed-in-master.txt", "unchanged.txt", NULL },
	{ "new_file.txt", NULL },
	{ "new_file.txt", "unchanged.txt", NULL },
	{ NULL },
};

static char *affected[][5] = {
	{ "automergeable.txt", NULL },
	{ "changed-in-branch.txt", NULL },
	{ "conflicting.txt", NULL },
	{ "removed-in-branch.txt", NULL },
	{ "automergeable.txt", "changed-in-branch.txt", NULL },
	{ "automergeable.txt", "conflicting.txt", NULL },
	{ "automergeable.txt", "removed-in-branch.txt", NULL },
	{ "changed-in-branch.txt", "conflicting.txt", NULL },
	{ "changed-in-branch.txt", "removed-in-branch.txt", NULL },
	{ "conflicting.txt", "removed-in-branch.txt", NULL },
	{ "automergeable.txt", "changed-in-branch.txt", "conflicting.txt", NULL },
	{ "automergeable.txt", "changed-in-branch.txt", "removed-in-branch.txt", NULL },
	{ "automergeable.txt", "conflicting.txt", "removed-in-branch.txt", NULL },
	{ "changed-in-branch.txt", "conflicting.txt", "removed-in-branch.txt", NULL },
	{ "automergeable.txt", "changed-in-branch.txt", "conflicting.txt", "removed-in-branch.txt", NULL },
	{ NULL },
};

static char *result_contents[4][6] = {
	{ "automergeable.txt", AUTOMERGEABLE_MERGED_FILE, NULL, NULL },
	{ "changed-in-branch.txt", CHANGED_IN_BRANCH_FILE, NULL, NULL },
	{ "automergeable.txt", AUTOMERGEABLE_MERGED_FILE, "changed-in-branch.txt", CHANGED_IN_BRANCH_FILE, NULL, NULL },
	{ NULL }
};

void test_merge_workdir_dirty__initialize(void)
{
	repo = cl_git_sandbox_init(TEST_REPO_PATH);
	git_repository_index(&repo_index, repo);
}

void test_merge_workdir_dirty__cleanup(void)
{
	git_index_free(repo_index);
	cl_git_sandbox_cleanup();
}

static void set_core_autocrlf_to(git_repository *repo, bool value)
{
	git_config *cfg;

	cl_git_pass(git_repository_config(&cfg, repo));
	cl_git_pass(git_config_set_bool(cfg, "core.autocrlf", value));

	git_config_free(cfg);
}

static int merge_branch_with_strategy(unsigned int strategy)
{
	git_oid their_oids[1];
	git_annotated_commit *their_head;
	git_merge_options merge_opts = GIT_MERGE_OPTIONS_INIT;
	git_checkout_options checkout_opts = GIT_CHECKOUT_OPTIONS_INIT;
	int error;

	checkout_opts.checkout_strategy = strategy;
	cl_git_pass(git_oid_from_string(&their_oids[0], MERGE_BRANCH_OID, GIT_OID_SHA1));
	cl_git_pass(git_annotated_commit_lookup(&their_head, repo, &their_oids[0]));

	error = git_merge(repo, (const git_annotated_commit **)&their_head, 1, &merge_opts, &checkout_opts);

	git_annotated_commit_free(their_head);

	return error;
}

static int merge_branch(void)
{
	return merge_branch_with_strategy(GIT_CHECKOUT_SAFE);
}

static void write_files(char *files[])
{
	char *filename;
	git_str path = GIT_STR_INIT, content = GIT_STR_INIT;
	size_t i;

	for (i = 0, filename = files[i]; filename; filename = files[++i]) {
		git_str_clear(&path);
		git_str_clear(&content);

		git_str_printf(&path, "%s/%s", TEST_REPO_PATH, filename);
		git_str_printf(&content, "This is a dirty file in the working directory!\n\n"
			"It will not be staged!  Its filename is %s.\n", filename);

		cl_git_mkfile(path.ptr, content.ptr);
	}

	git_str_dispose(&path);
	git_str_dispose(&content);
}

static void hack_index(char *files[])
{
	char *filename;
	struct stat statbuf;
	git_str path = GIT_STR_INIT;
	git_index_entry *entry;
	struct p_timeval times[2];
	time_t now;
	size_t i;

	/* Update the index to suggest that checkout placed these files on
	 * disk, keeping the object id but updating the cache, which will
	 * emulate a Git implementation's different filter.
	 *
	 * We set the file's timestamp to before now to pretend that
	 * it was an old checkout so we don't trigger the racy
	 * protections would would check the content.
	 */

	now = time(NULL);
	times[0].tv_sec  = now - 5;
	times[0].tv_usec = 0;
	times[1].tv_sec  = now - 5;
	times[1].tv_usec = 0;

	for (i = 0, filename = files[i]; filename; filename = files[++i]) {
		git_str_clear(&path);

		cl_assert(entry = (git_index_entry *)
			git_index_get_bypath(repo_index, filename, 0));

		cl_git_pass(git_str_printf(&path, "%s/%s", TEST_REPO_PATH, filename));
		cl_git_pass(p_utimes(path.ptr, times));
		cl_git_pass(p_stat(path.ptr, &statbuf));

		entry->ctime.seconds = (int32_t)statbuf.st_ctime;
		entry->mtime.seconds = (int32_t)statbuf.st_mtime;
#if defined(GIT_NSEC)
		entry->ctime.nanoseconds = statbuf.st_ctime_nsec;
		entry->mtime.nanoseconds = statbuf.st_mtime_nsec;
#else
		entry->ctime.nanoseconds = 0;
		entry->mtime.nanoseconds = 0;
#endif
		entry->dev = statbuf.st_dev;
		entry->ino = statbuf.st_ino;
		entry->uid  = statbuf.st_uid;
		entry->gid  = statbuf.st_gid;
		entry->file_size = (uint32_t)statbuf.st_size;
	}

	git_str_dispose(&path);
}

static void stage_random_files(char *files[])
{
	char *filename;
	size_t i;

	write_files(files);

	for (i = 0, filename = files[i]; filename; filename = files[++i])
		cl_git_pass(git_index_add_bypath(repo_index, filename));
}

static void stage_content(char *content[])
{
	git_reference *head;
	git_object *head_object;
	git_str path = GIT_STR_INIT;
	char *filename, *text;
	size_t i;

	cl_git_pass(git_repository_head(&head, repo));
	cl_git_pass(git_reference_peel(&head_object, head, GIT_OBJECT_COMMIT));
	cl_git_pass(git_reset(repo, head_object, GIT_RESET_HARD, NULL));

	for (i = 0, filename = content[i], text = content[++i];
		filename && text;
		filename = content[++i], text = content[++i]) {

		git_str_clear(&path);

		cl_git_pass(git_str_printf(&path, "%s/%s", TEST_REPO_PATH, filename));

		cl_git_mkfile(path.ptr, text);
		cl_git_pass(git_index_add_bypath(repo_index, filename));
	}

	git_object_free(head_object);
	git_reference_free(head);
	git_str_dispose(&path);
}

static int merge_dirty_files(char *dirty_files[])
{
	git_reference *head;
	git_object *head_object;
	int error;

	cl_git_pass(git_repository_head(&head, repo));
	cl_git_pass(git_reference_peel(&head_object, head, GIT_OBJECT_COMMIT));
	cl_git_pass(git_reset(repo, head_object, GIT_RESET_HARD, NULL));

	write_files(dirty_files);

	error = merge_branch();

	git_object_free(head_object);
	git_reference_free(head);

	return error;
}

static int merge_differently_filtered_files(char *files[])
{
	git_reference *head;
	git_object *head_object;
	int error;

	cl_git_pass(git_repository_head(&head, repo));
	cl_git_pass(git_reference_peel(&head_object, head, GIT_OBJECT_COMMIT));
	cl_git_pass(git_reset(repo, head_object, GIT_RESET_HARD, NULL));

	/* Emulate checkout with a broken or misconfigured filter:  modify some
	 * files on-disk and then update the index with the updated file size
	 * and time, as if some filter applied them.  These files should not be
	 * treated as dirty since we created them.
	 *
	 * (Make sure to update the index stamp to defeat racy-git protections
	 * trying to sanity check the files in the index; those would rehash the
	 * files, showing them as dirty, the exact mechanism we're trying to avoid.)
	 */

	write_files(files);
	hack_index(files);

	cl_git_pass(git_index_write(repo_index));

	error = merge_branch();

	git_object_free(head_object);
	git_reference_free(head);

	return error;
}

static int merge_staged_files(char *staged_files[])
{
	stage_random_files(staged_files);
	return merge_branch();
}

void test_merge_workdir_dirty__unaffected_dirty_files_allowed(void)
{
	char **files;
	size_t i;

	for (i = 0, files = unaffected[i]; files[0]; files = unaffected[++i])
		cl_git_pass(merge_dirty_files(files));
}

void test_merge_workdir_dirty__unstaged_deletes_maintained(void)
{
	git_reference *head;
	git_object *head_object;

	cl_git_pass(git_repository_head(&head, repo));
	cl_git_pass(git_reference_peel(&head_object, head, GIT_OBJECT_COMMIT));
	cl_git_pass(git_reset(repo, head_object, GIT_RESET_HARD, NULL));

	cl_git_pass(p_unlink("merge-resolve/unchanged.txt"));

	cl_git_pass(merge_branch());

	git_object_free(head_object);
	git_reference_free(head);
}

void test_merge_workdir_dirty__affected_dirty_files_disallowed(void)
{
	char **files;
	size_t i;

	for (i = 0, files = affected[i]; files[0]; files = affected[++i])
		cl_git_fail(merge_dirty_files(files));
}

void test_merge_workdir_dirty__staged_files_in_index_disallowed(void)
{
	char **files;
	size_t i;

	for (i = 0, files = unaffected[i]; files[0]; files = unaffected[++i])
		cl_git_fail(merge_staged_files(files));

	for (i = 0, files = affected[i]; files[0]; files = affected[++i])
		cl_git_fail(merge_staged_files(files));
}

void test_merge_workdir_dirty__identical_staged_files_allowed(void)
{
	char **content;
	size_t i;

	set_core_autocrlf_to(repo, false);

	for (i = 0, content = result_contents[i]; content[0]; content = result_contents[++i]) {
		stage_content(content);

		cl_git_pass(git_index_write(repo_index));
		cl_git_pass(merge_branch());
	}
}

void test_merge_workdir_dirty__honors_cache(void)
{
	char **files;
	size_t i;

	for (i = 0, files = affected[i]; files[0]; files = affected[++i])
		cl_git_pass(merge_differently_filtered_files(files));
}

static void reset_hard(const char *rev)
{
	git_object *target;

	cl_git_pass(git_revparse_single(&target, repo, rev));
	cl_git_pass(git_reset(repo, target, GIT_RESET_HARD, NULL));
	git_object_free(target);
}

static void set_bit_at_head(const char *path, bool assume_unchanged)
{
	reset_hard("HEAD");

	/*
	 * git_reset doesn't refresh the stat data of unchanged files, and
	 * an entry with either bit is only compared by its stat data
	 */
	cl_git_pass(git_index_read(repo_index, true));
	cl_git_pass(git_index_add_bypath(repo_index, path));
	if (assume_unchanged)
		set_assume_unchanged(repo_index, path, true);
	else
		set_skip_worktree(repo_index, path, true);
	cl_git_pass(git_index_write(repo_index));
}

static void skip_worktree_at_head(const char *path)
{
	set_bit_at_head(path, false);
}

static void reset_and_set_bit(
	const char *path, const char *content, bool assume_unchanged)
{
	git_str full = GIT_STR_INIT;

	set_bit_at_head(path, assume_unchanged);

	cl_git_pass(git_str_joinpath(&full, TEST_REPO_PATH, path));
	if (content)
		cl_git_rewritefile(full.ptr, content);
	else
		cl_must_pass(p_unlink(full.ptr));
	git_str_dispose(&full);
}

static void reset_and_skip_worktree(const char *path, const char *content)
{
	reset_and_set_bit(path, content, false);
}

void test_merge_workdir_dirty__affected_dirty_skip_worktree_file_disallowed(void)
{
	/*
	 * git: "Your local changes to the following files would be
	 * overwritten by merge"; the diff treats the file as unmodified
	 */
	reset_and_skip_worktree("changed-in-branch.txt", "local\n");

	cl_git_fail_with(GIT_ECONFLICT, merge_branch_with_strategy(
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS));
	cl_assert_equal_file("local\n", 0, TEST_REPO_PATH "/changed-in-branch.txt");
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
}

void test_merge_workdir_dirty__missing_skip_worktree_file_allowed(void)
{
	/* git writes the merged file and keeps the bit */
	reset_and_skip_worktree("changed-in-branch.txt", NULL);

	cl_git_pass(merge_branch());
	cl_assert_equal_file(CHANGED_IN_BRANCH_FILE, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	assert_repo_index_entry(repo, "changed-in-branch.txt",
		"4eb04c9e79e88f6640d01ff5b25ca2a60764f216",
		GIT_FILEMODE_BLOB, true);
}

void test_merge_workdir_dirty__skip_worktree_file_with_new_stat_disallowed(void)
{
	/*
	 * git doesn't refresh the stat data of a skip-worktree entry, so a
	 * file with the same content but a different mtime has local changes
	 */
	git_str content = GIT_STR_INIT;

	cl_git_pass(git_futils_readbuffer(&content,
		TEST_REPO_PATH "/changed-in-branch.txt"));
	reset_and_skip_worktree("changed-in-branch.txt", content.ptr);

	set_file_mtime(TEST_REPO_PATH "/changed-in-branch.txt", 1000000000);

	cl_git_fail_with(GIT_ECONFLICT, merge_branch_with_strategy(
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS));
	cl_assert_equal_file(content.ptr, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
	git_str_dispose(&content);
}

#define CHANGED_IN_BRANCH_BASE_ID "ab6c44a2e84492ad4b41bb6bac87353e9d02ac8b"

static void assert_skip_worktree_merge_disallowed(void)
{
	cl_git_fail_with(GIT_ECONFLICT, merge_branch_with_strategy(
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS));
	assert_repo_index_entry(repo, "changed-in-branch.txt",
		CHANGED_IN_BRANCH_BASE_ID, GIT_FILEMODE_BLOB, true);
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
}

void test_merge_workdir_dirty__clean_skip_worktree_file_allowed(void)
{
	/* git writes the merged file and keeps the bit */
	skip_worktree_at_head("changed-in-branch.txt");

	cl_git_pass(merge_branch());
	cl_assert_equal_file(CHANGED_IN_BRANCH_FILE, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	assert_repo_index_entry(repo, "changed-in-branch.txt",
		"4eb04c9e79e88f6640d01ff5b25ca2a60764f216",
		GIT_FILEMODE_BLOB, true);
}

void test_merge_workdir_dirty__skip_worktree_file_with_new_mode_disallowed(void)
{
	/* git compares the executable bit when core.filemode is true */
	if (!cl_is_chmod_supported())
		cl_skip();

	cl_repo_set_bool(repo, "core.filemode", true);
	cl_repo_set_bool(repo, "core.trustctime", false);
	skip_worktree_at_head("changed-in-branch.txt");
	cl_must_pass(p_chmod(TEST_REPO_PATH "/changed-in-branch.txt", 0755));

	assert_skip_worktree_merge_disallowed();
}

void test_merge_workdir_dirty__skip_worktree_file_with_new_mode_allowed_without_filemode(void)
{
	if (!cl_is_chmod_supported())
		cl_skip();

	cl_repo_set_bool(repo, "core.filemode", false);
	cl_repo_set_bool(repo, "core.trustctime", false);
	skip_worktree_at_head("changed-in-branch.txt");
	cl_must_pass(p_chmod(TEST_REPO_PATH "/changed-in-branch.txt", 0755));

	cl_git_pass(merge_branch());
	cl_assert_equal_file(CHANGED_IN_BRANCH_FILE, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
}

void test_merge_workdir_dirty__skip_worktree_file_replaced_by_folder_disallowed(void)
{
	skip_worktree_at_head("changed-in-branch.txt");
	cl_must_pass(p_unlink(TEST_REPO_PATH "/changed-in-branch.txt"));
	cl_must_pass(p_mkdir(TEST_REPO_PATH "/changed-in-branch.txt", 0777));
	cl_git_mkfile(TEST_REPO_PATH "/changed-in-branch.txt/inner", "x\n");

	assert_skip_worktree_merge_disallowed();
	cl_assert(git_fs_path_isfile(
		TEST_REPO_PATH "/changed-in-branch.txt/inner"));
}

void test_merge_workdir_dirty__skip_worktree_file_replaced_by_symlink_disallowed(void)
{
	if (!git_fs_path_supports_symlinks(TEST_REPO_PATH "/test"))
		cl_skip();

	cl_repo_set_bool(repo, "core.symlinks", true);
	skip_worktree_at_head("changed-in-branch.txt");
	cl_must_pass(p_unlink(TEST_REPO_PATH "/changed-in-branch.txt"));
	cl_must_pass(p_symlink("unchanged.txt",
		TEST_REPO_PATH "/changed-in-branch.txt"));

	assert_skip_worktree_merge_disallowed();
	cl_assert(git_fs_path_islink(TEST_REPO_PATH "/changed-in-branch.txt"));
}

void test_merge_workdir_dirty__skip_worktree_file_under_a_file_disallowed(void)
{
	/*
	 * git only accepts a missing file (ENOENT); a file where the
	 * parent folder was (ENOTDIR) counts as a local change
	 */
	git_oid theirs;
	git_annotated_commit *their_head;
	git_merge_options merge_opts = GIT_MERGE_OPTIONS_INIT;
	git_checkout_options checkout_opts = GIT_CHECKOUT_OPTIONS_INIT;

	reset_hard("HEAD");
	cl_must_pass(p_mkdir(TEST_REPO_PATH "/dir", 0777));
	cl_git_mkfile(TEST_REPO_PATH "/dir/nested.txt", "base\n");
	cl_git_pass(git_index_add_bypath(repo_index, "dir/nested.txt"));
	cl_git_pass(git_index_write(repo_index));
	cl_repo_commit_from_index(NULL, repo, NULL, 0, "base");

	cl_git_rewritefile(TEST_REPO_PATH "/dir/nested.txt", "theirs\n");
	cl_git_pass(git_index_add_bypath(repo_index, "dir/nested.txt"));
	cl_git_pass(git_index_write(repo_index));
	cl_repo_commit_from_index(&theirs, repo, NULL, 0, "theirs");

	reset_hard("HEAD~1");
	skip_worktree_at_head("dir/nested.txt");
	cl_git_pass(git_futils_rmdir_r(TEST_REPO_PATH "/dir", NULL,
		GIT_RMDIR_REMOVE_FILES));
	cl_git_mkfile(TEST_REPO_PATH "/dir", "a file\n");

	checkout_opts.checkout_strategy =
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS;
	cl_git_pass(git_annotated_commit_lookup(&their_head, repo, &theirs));
	cl_git_fail_with(GIT_ECONFLICT, git_merge(repo,
		(const git_annotated_commit **)&their_head, 1,
		&merge_opts, &checkout_opts));
	git_annotated_commit_free(their_head);

	assert_repo_index_entry(repo, "dir/nested.txt",
		"df967b96a579e45a18b8251732d16804b2e56a55", GIT_FILEMODE_BLOB,
		true);
	cl_assert_equal_file("a file\n", 0, TEST_REPO_PATH "/dir");
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
}

void test_merge_workdir_dirty__affected_dirty_assume_unchanged_file_disallowed(void)
{
	/* git checks the stat data of an assume-unchanged file too */
	reset_and_set_bit("changed-in-branch.txt", "local\n", true);

	cl_git_fail_with(GIT_ECONFLICT, merge_branch_with_strategy(
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS));
	cl_assert_equal_file("local\n", 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
}

void test_merge_workdir_dirty__assume_unchanged_file_with_new_stat_disallowed(void)
{
	git_str content = GIT_STR_INIT;

	cl_git_pass(git_futils_readbuffer(&content,
		TEST_REPO_PATH "/changed-in-branch.txt"));
	reset_and_set_bit("changed-in-branch.txt", content.ptr, true);

	set_file_mtime(TEST_REPO_PATH "/changed-in-branch.txt", 1000000000);

	cl_git_fail_with(GIT_ECONFLICT, merge_branch_with_strategy(
		GIT_CHECKOUT_SAFE | GIT_CHECKOUT_ALLOW_CONFLICTS));
	cl_assert_equal_file(content.ptr, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	cl_assert(!git_fs_path_exists(TEST_REPO_PATH "/.git/MERGE_HEAD"));
	git_str_dispose(&content);
}

void test_merge_workdir_dirty__missing_assume_unchanged_file(void)
{
	/* git writes the merged file, and the new entry has no bit */
	reset_and_set_bit("changed-in-branch.txt", NULL, true);

	cl_git_pass(merge_branch());
	cl_assert_equal_file(CHANGED_IN_BRANCH_FILE, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");
	assert_repo_index_entry(repo, "changed-in-branch.txt",
		"4eb04c9e79e88f6640d01ff5b25ca2a60764f216",
		GIT_FILEMODE_BLOB, false);
	assert_repo_assume_unchanged(repo, "changed-in-branch.txt", false);
}

void test_merge_workdir_dirty__racy_crlf_skip_worktree_file_allowed(void)
{
	/*
	 * the content of a racy entry is hashed only to compare it, so
	 * core.safecrlf doesn't stop the merge
	 */
	git_str lf = GIT_STR_INIT, crlf = GIT_STR_INIT;

	reset_hard("HEAD");
	cl_git_pass(git_futils_readbuffer(&lf,
		TEST_REPO_PATH "/changed-in-branch.txt"));
	cl_git_pass(git_str_lf_to_crlf(&crlf, &lf));
	cl_git_rewritefile(TEST_REPO_PATH "/changed-in-branch.txt", crlf.ptr);
	set_file_mtime(TEST_REPO_PATH "/changed-in-branch.txt",
		time(NULL) + 1000);

	cl_repo_set_string(repo, "core.autocrlf", "input");
	cl_git_pass(git_index_read(repo_index, true));
	cl_git_pass(git_index_add_bypath(repo_index, "changed-in-branch.txt"));
	set_skip_worktree(repo_index, "changed-in-branch.txt", true);
	cl_git_pass(git_index_write(repo_index));
	cl_repo_set_bool(repo, "core.safecrlf", true);

	assert_repo_index_entry(repo, "changed-in-branch.txt",
		CHANGED_IN_BRANCH_BASE_ID, GIT_FILEMODE_BLOB, true);

	cl_git_pass(merge_branch());
	cl_assert_equal_file(CHANGED_IN_BRANCH_FILE, 0,
		TEST_REPO_PATH "/changed-in-branch.txt");

	git_str_dispose(&lf);
	git_str_dispose(&crlf);
}

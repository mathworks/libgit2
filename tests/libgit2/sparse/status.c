#include "clar_libgit2.h"
#include "posix.h"
#include "fs_path.h"

static git_repository *g_repo = NULL;

void test_sparse_status__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
}

void test_sparse_status__cleanup(void)
{
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

static size_t count_status(unsigned int flags, const char *path, int *status)
{
	git_status_options opts = GIT_STATUS_OPTIONS_INIT;
	git_status_list *list;
	const git_status_entry *entry;
	const char *entry_path;
	size_t i, count = 0;

	opts.flags = flags;
	cl_git_pass(git_status_list_new(&list, g_repo, &opts));

	for (i = 0; i < git_status_list_entrycount(list); i++) {
		entry = git_status_byindex(list, i);
		entry_path = entry->index_to_workdir ?
			entry->index_to_workdir->old_file.path :
			entry->head_to_index->old_file.path;

		if (strcmp(entry_path, path) == 0) {
			*status = entry->status;
			count++;
		}
	}

	git_status_list_free(list);
	return count;
}

void test_sparse_status__missing_out_of_cone_files_are_unmodified(void)
{
	git_status_list *list;
	unsigned int status;
	int found = -1;

	/* b/fileA.txt and b/d/fileA.txt are skip-worktree and missing */
	cl_assert(!git_fs_path_exists("sparse/b"));

	cl_git_pass(git_status_list_new(&list, g_repo, NULL));
	cl_assert_equal_sz(0, git_status_list_entrycount(list));
	git_status_list_free(list);

	cl_assert_equal_sz(1, count_status(GIT_STATUS_OPT_DEFAULTS |
		GIT_STATUS_OPT_INCLUDE_UNMODIFIED, "b/fileA.txt", &found));
	cl_assert_equal_i(GIT_STATUS_CURRENT, found);

	cl_git_pass(git_status_file(&status, g_repo, "b/d/fileA.txt"));
	cl_assert_equal_i(GIT_STATUS_CURRENT, status);
}

void test_sparse_status__untracked_out_of_cone_file_is_untracked(void)
{
	int found = -1;

	cl_must_pass(p_mkdir("sparse/b", 0777));
	cl_git_mkfile("sparse/b/untracked.txt", "untracked\n");

	cl_assert_equal_sz(1, count_status(GIT_STATUS_OPT_DEFAULTS |
		GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS, "b/untracked.txt",
		&found));
	cl_assert_equal_i(GIT_STATUS_WT_NEW, found);
	cl_assert_equal_sz(0, count_status(GIT_STATUS_OPT_DEFAULTS,
		"b/fileA.txt", &found));
}

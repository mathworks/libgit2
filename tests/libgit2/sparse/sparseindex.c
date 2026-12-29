#include "clar_libgit2.h"
#include "futils.h"

/*
 * The "sparse_index" repository has the cone of "sparse", made with
 * "git sparse-checkout init --cone --sparse-index".  Its index has the
 * folder entry "b/" and the "sdir" extension.
 */
static git_repository *g_repo = NULL;
static git_str g_index_data = GIT_STR_INIT;

void test_sparse_sparseindex__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse_index");
	cl_git_pass(git_futils_readbuffer(&g_index_data,
		"sparse_index/.git/index"));
}

void test_sparse_sparseindex__cleanup(void)
{
	git_str_dispose(&g_index_data);
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

static void assert_not_supported(int error)
{
	const git_error *e = git_error_last();

	cl_assert_equal_i(GIT_ENOTSUPPORTED, error);
	cl_assert(e != NULL);
	cl_assert(strstr(e->message, "sparse index") != NULL);
	cl_assert(strstr(e->message,
		"git sparse-checkout init --no-sparse-index") != NULL);
}

static void assert_index_unchanged(void)
{
	git_str data = GIT_STR_INIT;

	cl_git_pass(git_futils_readbuffer(&data, "sparse_index/.git/index"));
	cl_assert_equal_i(g_index_data.size, data.size);
	cl_assert(memcmp(g_index_data.ptr, data.ptr, data.size) == 0);
	git_str_dispose(&data);
}

void test_sparse_sparseindex__index_is_refused(void)
{
	git_index *index = NULL;

	assert_not_supported(git_repository_index(&index, g_repo));
	cl_assert(index == NULL);
	assert_index_unchanged();
}

void test_sparse_sparseindex__status_is_refused(void)
{
	git_status *status = NULL;

	assert_not_supported(git_status_workdir(&status, g_repo, NULL));
	assert_index_unchanged();
}

void test_sparse_sparseindex__checkout_is_refused(void)
{
	git_checkout_options opts = GIT_CHECKOUT_OPTIONS_INIT;

	opts.checkout_strategy = GIT_CHECKOUT_FORCE;
	assert_not_supported(git_checkout_head(g_repo, &opts));
	assert_index_unchanged();
}

void test_sparse_sparseindex__reset_is_refused(void)
{
	git_object *head;

	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	assert_not_supported(git_reset(g_repo, head, GIT_RESET_MIXED, NULL));
	assert_not_supported(git_reset(g_repo, head, GIT_RESET_HARD, NULL));
	git_object_free(head);
	assert_index_unchanged();
}

void test_sparse_sparseindex__merge_is_refused(void)
{
	git_reference *head;
	git_annotated_commit *commit;
	const git_annotated_commit *heads[1];

	cl_git_pass(git_repository_head(&head, g_repo));
	cl_git_pass(git_annotated_commit_from_ref(&commit, g_repo, head));
	heads[0] = commit;

	assert_not_supported(git_merge(g_repo, heads, 1, NULL, NULL));

	git_annotated_commit_free(commit);
	git_reference_free(head);
	assert_index_unchanged();
}

void test_sparse_sparseindex__cherrypick_and_revert_are_refused(void)
{
	git_object *head;

	/*
	 * the clean-up after the failure clears the error message, so only
	 * the error code is checked
	 */
	cl_git_pass(git_revparse_single(&head, g_repo, "HEAD"));
	cl_assert_equal_i(GIT_ENOTSUPPORTED,
		git_cherrypick(g_repo, (git_commit *)head, NULL));
	cl_assert_equal_i(GIT_ENOTSUPPORTED,
		git_revert(g_repo, (git_commit *)head, NULL));
	git_object_free(head);
	assert_index_unchanged();
}

void test_sparse_sparseindex__stash_is_refused(void)
{
	git_signature *sig;
	git_oid id;

	cl_git_pass(git_signature_now(&sig, "t", "t@example.com"));
	cl_git_rewritefile("sparse_index/a/fileA.txt", "changed\n");

	assert_not_supported(
		git_stash_save(&id, g_repo, sig, NULL, GIT_STASH_DEFAULT));

	git_signature_free(sig);
	assert_index_unchanged();
}

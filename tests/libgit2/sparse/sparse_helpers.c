#include "clar_libgit2.h"
#include "sparse/sparse_helpers.h"

void set_cone(const char *patterns)
{
	cl_git_rewritefile("sparse/.git/info/sparse-checkout", patterns);
}

void assert_status_count(git_repository *repo, size_t expected)
{
	git_status_options opts = GIT_STATUS_OPTIONS_INIT;
	git_status *list;

	opts.flags = STATUS_ALL;
	cl_git_pass(git_status_workdir(&list, repo, &opts));
	cl_assert_equal_sz(expected, git_status_entrycount(list));
	git_status_free(list);
}

void commit_replacing_skip_file(
	git_oid *out,
	git_repository *repo,
	const char *branch,
	const char *new_path)
{
	git_index *index;
	git_index_entry entry = {{ 0 }};
	git_object *head;
	git_tree *tree;
	git_signature *sig;
	git_str ref = GIT_STR_INIT;
	git_oid tree_id;

	cl_git_pass(git_repository_index(&index, repo));
	cl_git_pass(git_index_remove_bypath(index, "b/fileA.txt"));
	if (new_path != NULL) {
		entry.path = new_path;
		entry.mode = GIT_FILEMODE_BLOB;
		cl_git_pass(git_index_add_from_buffer(index, &entry, "x\n", 2));
	}
	cl_git_pass(git_index_write_tree(&tree_id, index));
	cl_git_pass(git_index_read(index, true));
	git_index_free(index);

	cl_git_pass(git_revparse_single(&head, repo, "HEAD"));
	cl_git_pass(git_tree_lookup(&tree, repo, &tree_id));
	cl_git_pass(git_signature_now(&sig, "test", "test@example.com"));
	if (branch != NULL)
		cl_git_pass(git_str_printf(&ref, "refs/heads/%s", branch));
	cl_git_pass(git_commit_create_v(out, repo, branch ? ref.ptr : NULL,
		sig, sig, NULL, "replace b/fileA.txt", tree, 1,
		(git_commit *)head));
	git_str_dispose(&ref);
	git_signature_free(sig);
	git_tree_free(tree);
	git_object_free(head);
}

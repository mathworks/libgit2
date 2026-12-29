#include "clar_libgit2.h"
#include "posix.h"
#include "sparse_checkout.h"
#include "futils.h"
#include "repository.h"

static git_repository *g_repo = NULL;
static git_sparse_checkout *g_sc = NULL;

void test_sparse_path__initialize(void)
{
	g_repo = cl_git_sandbox_init("sparse");
}

void test_sparse_path__cleanup(void)
{
	git_sparse_checkout__free(g_sc);
	g_sc = NULL;
	cl_git_sandbox_cleanup();
	g_repo = NULL;
}

static void load(void)
{
	git_sparse_checkout__free(g_sc);
	g_sc = NULL;
	cl_git_pass(git_sparse_checkout__load(&g_sc, g_repo));
}

static void load_patterns(const char *patterns)
{
	cl_git_rewritefile("sparse/.git/info/sparse-checkout", patterns);
	load();
}

static void assert_included_(
	bool expected,
	const char *path,
	const char *file,
	const char *func,
	int line)
{
	clar__assert_equal(
		file, func, line, path, 1, "%d", (int)expected,
		(int)git_sparse_checkout__includes(g_sc, path));
}

#define assert_included(expected, path) \
	assert_included_(expected, path, __FILE__, __func__, __LINE__)

/* the fixture sets core.sparseCheckout* in config.worktree */
static void set_worktree_bool(const char *name, int value)
{
	git_config *cfg, *worktree;

	cl_git_pass(git_repository_config(&cfg, g_repo));
	cl_git_pass(git_config_open_level(
		&worktree, cfg, GIT_CONFIG_LEVEL_WORKTREE));
	cl_git_pass(git_config_set_bool(worktree, name, value));
	git_config_free(worktree);
	git_config_free(cfg);

	/* a level's config has no owner, so it doesn't clear the cache */
	git_repository__configmap_lookup_cache_clear(g_repo);
}

void test_sparse_path__basic(void)
{
	load();
	cl_assert(g_sc != NULL);

	assert_included(true, "fileA.txt");
	assert_included(true, "fileB.txt");
	assert_included(true, "c");
	assert_included(true, "c/fileA.txt");
	assert_included(true, "c/d");
	assert_included(true, "c/d/fileA.txt");
	assert_included(true, "c/d/fileB.txt");
	assert_included(true, "c/d/e/fileB.txt");
	assert_included(false, "b/fileA.txt");
	assert_included(false, "b/d/fileA.txt");

	assert_included(true, "c/");
	assert_included(true, "c/d/");
	assert_included(true, "c/d/e/");
	assert_included(true, "c/d/e/f/");
	assert_included(true, "c/d/e/f/g/");

	assert_included(true, "b");
	assert_included(false, "b/");

	assert_included(true, "doesnotexist.txt");
	assert_included(false, "does/not/exist.txt");

	assert_included(false, "/");
}

void test_sparse_path__recursive_dirs(void)
{
	load();

	assert_included(true, "a/fileA.txt");
	assert_included(true, "a/x/y.txt");
	assert_included(true, "a/x/y/z.txt");
	assert_included(true, "a/");
	assert_included(true, "a/x/");
	assert_included(false, "ab/fileA.txt");
	assert_included(false, "c/e/fileA.txt");
	assert_included(false, "c/e/");
}

void test_sparse_path__dot_dirs(void)
{
	load_patterns("/*\n!/*/\n/.github/\n/x/.y/\n");

	assert_included(true, ".github/f");
	assert_included(true, ".github/x/y");
	assert_included(true, "x/.y/z/f");
	assert_included(false, "x/f");
	assert_included(false, ".git-hub/f");
	assert_included(false, "x/z/f");
}

void test_sparse_path__ignore_case(void)
{
	/* the sandbox sets core.ignorecase to match the filesystem */
	cl_repo_set_bool(g_repo, "core.ignorecase", true);
	load();

	assert_included(true, "C/fileA.txt");
	assert_included(true, "A/x");
	assert_included(true, "C/D/x/y");
	assert_included(true, "c/D/");
	assert_included(false, "B/fileA.txt");

	cl_repo_set_bool(g_repo, "core.ignorecase", false);
	load();

	assert_included(false, "C/fileA.txt");
	assert_included(false, "A/x");
	assert_included(true, "c/fileA.txt");
}

void test_sparse_path__not_cone_patterns_are_inactive(void)
{
	const char *patterns[] = {
		"*.c\n",
		"/a/b/c",
		" #comment",
		"/*\n!/*/\n/a/b\n",
		"/*\n!/*/\n!/a/*/\n/a/\n",
		"/*\n!/*/\n/a/\n!/a/*/\n/a/\n",
		"/*\n!/*/\n/a**/\n",
		"/*\n!/*/\n/a/\n!/abc/\n",
		"/*\n!/*/\n/a/*/\n",
		"/*\n!/*/\n   \n/a/\n",
		"/*\n!/*/\n/a?/\n",
		"/*\n!/*/\n/[ab]/\n",
		"/*\n!/*/\n\r\n/a/\n",
		NULL
	};
	size_t i;

	for (i = 0; patterns[i]; i++) {
		load_patterns(patterns[i]);
		clar__assert(g_sc == NULL, __FILE__, __func__, __LINE__,
			"patterns were treated as cone patterns",
			patterns[i], 1);
		assert_included(true, "b/fileA.txt");
	}
}

void test_sparse_path__inactive_config(void)
{
	set_worktree_bool("core.sparseCheckoutCone", false);
	load();
	cl_assert(g_sc == NULL);

	set_worktree_bool("core.sparseCheckoutCone", true);
	set_worktree_bool("core.sparseCheckout", false);
	load();
	cl_assert(g_sc == NULL);

	set_worktree_bool("core.sparseCheckout", true);
	load();
	cl_assert(g_sc != NULL);

	cl_must_pass(p_unlink("sparse/.git/info/sparse-checkout"));
	load();
	cl_assert(g_sc == NULL);
}

void test_sparse_path__cone_unset_is_not_cone(void)
{
	git_config *cfg, *worktree;

	/* git defaults core.sparseCheckoutCone to false */
	cl_git_pass(git_repository_config(&cfg, g_repo));
	cl_git_pass(git_config_open_level(
		&worktree, cfg, GIT_CONFIG_LEVEL_WORKTREE));
	cl_git_pass(git_config_delete_entry(
		worktree, "core.sparseCheckoutCone"));
	git_config_free(worktree);
	git_config_free(cfg);
	git_repository__configmap_lookup_cache_clear(g_repo);

	load();
	cl_assert(g_sc == NULL);
}

void test_sparse_path__escaped_glob(void)
{
	load_patterns("/*\n!/*/\n/a\\*b/\n/x\\?/\n");

	assert_included(true, "a*b/f");
	assert_included(true, "x?/y/f");
	assert_included(false, "axb/f");
	assert_included(false, "a\\*b/f");
	assert_included(false, "xy/f");
}

void test_sparse_path__line_endings_comments_and_spaces(void)
{
	load_patterns("# comment\r\n/*\r\n!/*/\r\n/a/ \r\n\n# x\n");
	cl_assert(g_sc != NULL);

	assert_included(true, "a/x/y.txt");
	assert_included(true, "fileA.txt");
	assert_included(false, "c/fileA.txt");
}

void test_sparse_path__full_cone(void)
{
	load_patterns("/*\n");

	assert_included(true, "b/fileA.txt");
	assert_included(true, "b/d/");
	assert_included(true, "fileA.txt");
}

void test_sparse_path__empty_file_has_only_root(void)
{
	load_patterns("");

	assert_included(true, "fileA.txt");
	assert_included(false, "a/fileA.txt");
	assert_included(false, "a/");
}

void test_sparse_path__odd_paths(void)
{
	load();

	assert_included(false, "/");
	assert_included(false, "//");
	/* git includes the empty path as a root file; just don't crash */
	(void)git_sparse_checkout__includes(g_sc, "");
}

void test_sparse_path__worktree_has_own_patterns(void)
{
	git_reference *head, *branch;
	git_commit *commit;
	git_worktree *wt;
	git_repository *wtrepo;
	git_worktree_add_options opts = GIT_WORKTREE_ADD_OPTIONS_INIT;
	git_sparse_checkout *wtsc = NULL;
	git_str path = GIT_STR_INIT;

	cl_git_pass(git_repository_head(&head, g_repo));
	cl_git_pass(git_commit_lookup(
		&commit, g_repo, git_reference_target(head)));
	cl_git_pass(git_branch_create(&branch, g_repo, "wt", commit, 0));
	opts.ref = branch;
	opts.checkout_options.checkout_strategy = GIT_CHECKOUT_NONE;
	cl_git_pass(git_str_joinpath(&path, clar_sandbox_path(), "sparse-wt"));
	cl_git_pass(git_worktree_add(&wt, g_repo, "wt", path.ptr, &opts));
	cl_git_pass(git_repository_open_from_worktree(&wtrepo, wt));

	cl_git_rewritefile("sparse/.git/worktrees/wt/config.worktree",
		"[core]\n\tsparseCheckout = true\n"
		"\tsparseCheckoutCone = true\n");
	cl_must_pass(p_mkdir("sparse/.git/worktrees/wt/info", 0777));
	cl_git_mkfile("sparse/.git/worktrees/wt/info/sparse-checkout",
		"/*\n!/*/\n/b/\n");

	cl_git_pass(git_sparse_checkout__load(&wtsc, wtrepo));
	cl_assert(wtsc != NULL);
	cl_assert(git_sparse_checkout__includes(wtsc, "b/fileA.txt"));
	cl_assert(!git_sparse_checkout__includes(wtsc, "a/fileA.txt"));

	load();
	assert_included(false, "b/fileA.txt");
	assert_included(true, "a/fileA.txt");

	git_sparse_checkout__free(wtsc);
	git_repository_free(wtrepo);
	git_worktree_free(wt);
	git_reference_free(branch);
	git_commit_free(commit);
	git_reference_free(head);
	git_str_dispose(&path);
	cl_fixture_cleanup("sparse-wt");
}

void test_sparse_path__escaped_star_is_a_folder_name(void)
{
	load_patterns("/*\n!/*/\n/a/\n!/a/*/\n/a/\\*/\n");
	cl_assert(g_sc != NULL);

	assert_included(true, "a/*/f");
	assert_included(false, "a/other/f");
}

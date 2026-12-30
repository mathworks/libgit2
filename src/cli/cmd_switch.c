/*
 * Copyright (C) the libgit2 contributors. All rights reserved.
 *
 * This file is part of libgit2, distributed under the GNU GPL v2 with
 * a Linking Exception. For full terms see the included COPYING file.
 */

#include <stdio.h>
#include <git2.h>
#include "common.h"
#include "cmd.h"
#include "error.h"
#include "progress.h"

#define COMMAND_NAME "switch"

static char *create, *force_create, *arg1, *extra;
static int detach, force, quiet, no_guess;

static cli_progress progress = CLI_PROGRESS_INIT;

/*
 * "-c" is "--create" here, so this command doesn't take the common
 * "-c <key>=<value>" option.
 */
static const cli_opt_spec opts[] = {
	{ CLI_COMMON_OPT_HELP },
	{ CLI_COMMON_OPT_NO_PAGER },

	{ CLI_OPT_TYPE_VALUE,     "create",          'c', &create,       0,
	  CLI_OPT_USAGE_DEFAULT,  "new-branch",     "create a new branch and switch to it" },
	{ CLI_OPT_TYPE_VALUE,     "force-create",    'C', &force_create, 0,
	  CLI_OPT_USAGE_DEFAULT,  "new-branch",     "create or reset a branch and switch to it" },
	{ CLI_OPT_TYPE_SWITCH,    "detach",          'd', &detach,       1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,            "detach HEAD at the commit" },
	{ CLI_OPT_TYPE_SWITCH,    "force",           'f', &force,        1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,            "discard local changes" },
	{ CLI_OPT_TYPE_SWITCH,    "discard-changes",  0,  &force,        1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,            "discard local changes" },
	{ CLI_OPT_TYPE_SWITCH,    "no-guess",         0,  &no_guess,     1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,            "don't create a branch from a remote-tracking branch" },
	{ CLI_OPT_TYPE_SWITCH,    "quiet",           'q', &quiet,        1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,            "don't display informational messages" },
	{ CLI_OPT_TYPE_LITERAL },
	{ CLI_OPT_TYPE_ARG,       "branch",           0,  &arg1,         0,
	  CLI_OPT_USAGE_DEFAULT,  "branch",         "the branch to switch to, or the start of a new branch" },
	{ CLI_OPT_TYPE_ARG,       "extra",            0,  &extra,        0,
	  CLI_OPT_USAGE_HIDDEN,   NULL,             NULL },
	{ 0 }
};

typedef struct {
	git_str local_changes;
	git_str untracked;
} conflicts;

/* Errors that stop the command; the exit code is 128. */
static int fatal(const char *fmt, ...)
{
	cli_error__print(fmt);
	return CLI_EXIT_GIT;
}

static void print_help(void)
{
	cli_opt_usage_fprint(stdout, PROGRAM_NAME, COMMAND_NAME, opts, 0);
	printf("\n");

	printf("Switch to a branch, or detach HEAD at a commit.\n");
	printf("\n");

	printf("Options:\n");

	cli_opt_help_fprint(stdout, opts);
}

static int check_state(git_repository *repo)
{
	const char *op;

	switch (git_repository_state(repo)) {
	case GIT_REPOSITORY_STATE_NONE:
		return 0;
	case GIT_REPOSITORY_STATE_MERGE:
		op = "while merging";
		break;
	case GIT_REPOSITORY_STATE_REVERT:
	case GIT_REPOSITORY_STATE_REVERT_SEQUENCE:
		op = "while reverting";
		break;
	case GIT_REPOSITORY_STATE_CHERRYPICK:
	case GIT_REPOSITORY_STATE_CHERRYPICK_SEQUENCE:
		op = "while cherry-picking";
		break;
	case GIT_REPOSITORY_STATE_BISECT:
		op = "while bisecting";
		break;
	case GIT_REPOSITORY_STATE_APPLY_MAILBOX:
	case GIT_REPOSITORY_STATE_APPLY_MAILBOX_OR_REBASE:
		op = "in the middle of an am session";
		break;
	default:
		op = "while rebasing";
		break;
	}

	return fatal("cannot switch branch %s", op);
}

static int lookup_commit(
	git_commit **out,
	git_repository *repo,
	const char *spec)
{
	git_object *obj = NULL;
	int error;

	if ((error = git_revparse_single(&obj, repo, spec)) == 0)
		error = git_object_peel((git_object **)out, obj,
			GIT_OBJECT_COMMIT);

	git_object_free(obj);

	if (error == GIT_ENOTFOUND || error == GIT_EINVALIDSPEC ||
	    error == GIT_EAMBIGUOUS || error == GIT_EPEEL)
		return fatal("invalid reference: %s", spec);

	return error < 0 ? cli_error_git() : 0;
}

/*
 * Finds the one remote-tracking branch "<remote>/<name>".  Sets `*out`
 * to NULL when there is none.
 */
static int guess_remote_branch(
	git_reference **out,
	git_repository *repo,
	const char *name)
{
	git_strarray remotes = { 0 };
	git_reference *ref;
	git_str refname = GIT_STR_INIT;
	size_t i, found = 0;
	int ret = 0;

	*out = NULL;

	if (git_remote_list(&remotes, repo) < 0)
		return cli_error_git();

	for (i = 0; i < remotes.count; i++) {
		git_str_clear(&refname);

		if (git_str_printf(&refname, "refs/remotes/%s/%s",
				remotes.strings[i], name) < 0) {
			ret = cli_error_git();
			goto done;
		}

		if (git_reference_lookup(&ref, repo, refname.ptr) < 0)
			continue;

		found++;

		if (*out == NULL)
			*out = ref;
		else
			git_reference_free(ref);
	}

	if (found > 1) {
		ret = fatal("'%s' matched multiple (%d) remote tracking branches",
			name, (int)found);
		git_reference_free(*out);
		*out = NULL;
	}

done:
	git_error_clear();
	git_str_dispose(&refname);
	git_strarray_dispose(&remotes);
	return ret;
}

static int notify_conflict(
	git_checkout_notify_t why,
	const char *path,
	const git_diff_file *baseline,
	const git_diff_file *target,
	const git_diff_file *workdir,
	void *payload)
{
	conflicts *c = payload;
	git_str *list;

	GIT_UNUSED(why);
	GIT_UNUSED(target);

	list = (baseline == NULL && workdir != NULL) ?
		&c->untracked : &c->local_changes;

	return git_str_printf(list, "\t%s\n", path);
}

static int print_conflicts(conflicts *c)
{
	if (c->local_changes.size) {
		fprintf(stderr, "error: Your local changes to the following files would be overwritten by checkout:\n%s",
			c->local_changes.ptr);
		fprintf(stderr, "Please commit your changes or stash them before you switch branches.\n");
	}

	if (c->untracked.size) {
		fprintf(stderr, "error: The following untracked working tree files would be overwritten by checkout:\n%s",
			c->untracked.ptr);
		fprintf(stderr, "Please move or remove them before you switch branches.\n");
	}

	fprintf(stderr, "Aborting\n");
	return CLI_EXIT_ERROR;
}

static int checkout(git_repository *repo, git_commit *commit)
{
	git_checkout_options checkout_opts = GIT_CHECKOUT_OPTIONS_INIT;
	conflicts c = { GIT_STR_INIT, GIT_STR_INIT };
	int error, ret = 0;

	checkout_opts.checkout_strategy = force ?
		GIT_CHECKOUT_FORCE : GIT_CHECKOUT_SAFE;
	checkout_opts.notify_flags = GIT_CHECKOUT_NOTIFY_CONFLICT;
	checkout_opts.notify_cb = notify_conflict;
	checkout_opts.notify_payload = &c;

	if (!quiet) {
		checkout_opts.progress_cb = cli_progress_checkout;
		checkout_opts.progress_payload = &progress;
	}

	error = git_checkout_tree(repo, (git_object *)commit, &checkout_opts);
	cli_progress_finish(&progress);

	if (error == GIT_ECONFLICT &&
	    (c.local_changes.size || c.untracked.size))
		ret = print_conflicts(&c);
	else if (error < 0)
		ret = cli_error_git();

	git_str_dispose(&c.local_changes);
	git_str_dispose(&c.untracked);
	return ret;
}

/* Lists the tracked files that differ from the new HEAD, like "M\tpath". */
static int print_local_changes(git_repository *repo)
{
	git_status_options status_opts = GIT_STATUS_OPTIONS_INIT;
	git_status_list *status = NULL;
	const git_status_entry *entry;
	const char *path;
	size_t i;
	char c;

	status_opts.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
	status_opts.flags = 0;

	if (git_status_list_new(&status, repo, &status_opts) < 0)
		return cli_error_git();

	for (i = 0; i < git_status_list_entrycount(status); i++) {
		entry = git_status_byindex(status, i);

		if ((entry->status & GIT_STATUS_INDEX_NEW) &&
		    (entry->status & GIT_STATUS_WT_DELETED))
			continue;
		else if (entry->status & GIT_STATUS_INDEX_NEW)
			c = 'A';
		else if (entry->status &
			 (GIT_STATUS_INDEX_DELETED | GIT_STATUS_WT_DELETED))
			c = 'D';
		else if (entry->status &
			 (GIT_STATUS_INDEX_TYPECHANGE | GIT_STATUS_WT_TYPECHANGE))
			c = 'T';
		else
			c = 'M';

		path = entry->head_to_index ?
			entry->head_to_index->old_file.path :
			entry->index_to_workdir->old_file.path;

		printf("%c\t%s\n", c, path);
	}

	git_status_list_free(status);
	return 0;
}

static void print_commit(const char *prefix, git_commit *commit)
{
	git_buf short_id = GIT_BUF_INIT;
	const char *summary = git_commit_summary(commit);

	if (git_object_short_id(&short_id, (git_object *)commit) < 0)
		return;

	fprintf(stderr, "%s %s %s\n", prefix, short_id.ptr,
		summary ? summary : "");

	git_buf_dispose(&short_id);
}

/* The error for a name that resolves to something other than a branch. */
static int not_a_branch(git_repository *repo, const char *name)
{
	git_object *obj = NULL;
	git_reference *ref = NULL;
	const char *what = "commit ";

	if (git_revparse_ext(&obj, &ref, repo, name) < 0) {
		git_error_clear();
		return fatal("invalid reference: %s", name);
	}

	if (ref && git_reference_is_remote(ref))
		what = "remote branch ";
	else if (ref && git_reference_is_tag(ref))
		what = "tag ";
	else if (ref && git_reference_is_branch(ref))
		what = "";

	git_reference_free(ref);
	git_object_free(obj);

	return fatal("a branch is expected, got %s'%s'\n"
		"hint: If you want to detach HEAD at the commit, try again with the --detach option.",
		what, name);
}

/*
 * Finds the local branch to switch to.  When there is none, sets
 * `*upstream` to the one remote-tracking branch with that name.
 */
static int lookup_branch(
	git_reference **branch,
	git_reference **upstream,
	git_repository *repo,
	const char *name)
{
	git_object *obj = NULL;
	int ret;

	if (strcmp(name, "-") == 0)
		name = "@{-1}";

	if (strncmp(name, "@{-", 3) == 0) {
		if (git_revparse_ext(&obj, branch, repo, name) < 0) {
			git_error_clear();
			return fatal("invalid reference: %s", name);
		}

		git_object_free(obj);

		if (*branch && git_reference_is_branch(*branch))
			return 0;

		git_reference_free(*branch);
		*branch = NULL;
		return fatal("a branch is expected, got '%s'", name);
	}

	if (git_branch_lookup(branch, repo, name, GIT_BRANCH_LOCAL) == 0)
		return 0;

	git_error_clear();

	if (!no_guess &&
	    (ret = guess_remote_branch(upstream, repo, name)) != 0)
		return ret;

	return *upstream ? 0 : not_a_branch(repo, name);
}

static int check_branch_name(git_str *refname, const char *name)
{
	int valid = 0;

	if (git_branch_name_is_valid(&valid, name) < 0)
		return cli_error_git();

	if (!valid)
		return fatal("'%s' is not a valid branch name", name);

	if (git_str_printf(refname, "refs/heads/%s", name) < 0)
		return cli_error_git();

	return 0;
}

int cmd_switch(int argc, char **argv)
{
	git_repository *repo = NULL;
	git_reference *head = NULL, *branch = NULL, *upstream = NULL;
	git_commit *commit = NULL, *old_commit = NULL;
	git_annotated_commit *annotated = NULL;
	git_str refname = GIT_STR_INIT, log_message = GIT_STR_INIT;
	const char *new_branch, *start = NULL;
	cli_opt invalid_opt;
	bool was_detached, already_on = false, reset = false, on_branch;
	int error, ret = 0;

	if (cli_opt_parse(&invalid_opt, opts, argv + 1, argc - 1, CLI_OPT_PARSE_GNU))
		return cli_opt_usage_error(COMMAND_NAME, opts, &invalid_opt);

	if (cli_opt__show_help) {
		print_help();
		return 0;
	}

	new_branch = create ? create : force_create;

	if (create && force_create)
		return fatal("options '-c' and '-C' cannot be used together");
	if (new_branch && detach)
		return fatal("'--detach' cannot be used with '-c' or '-C'");
	if (!new_branch && !detach && !arg1)
		return fatal("missing branch or commit argument");
	if (extra)
		return fatal("only one reference expected");

	if (cli_repository_open(&repo, NULL) < 0) {
		ret = cli_error_git();
		goto done;
	}

	if ((ret = check_state(repo)) != 0)
		goto done;

	was_detached = git_repository_head_detached(repo) == 1;

	if ((error = git_repository_head(&head, repo)) == 0)
		error = git_reference_peel((git_object **)&old_commit,
			head, GIT_OBJECT_COMMIT);

	if (error == GIT_EUNBORNBRANCH) {
		git_error_clear();
	} else if (error < 0) {
		ret = cli_error_git();
		goto done;
	}

	if (new_branch) {
		if ((ret = check_branch_name(&refname, new_branch)) != 0)
			goto done;

		if (git_branch_lookup(&branch, repo, new_branch,
				GIT_BRANCH_LOCAL) == 0) {
			if (create) {
				ret = fatal("a branch named '%s' already exists",
					new_branch);
				goto done;
			}

			reset = true;
			git_reference_free(branch);
			branch = NULL;
		}

		git_error_clear();

		if (!old_commit && !arg1) {
			/* A new branch on an unborn HEAD is unborn too. */
			if (git_repository_set_head(repo, refname.ptr) < 0)
				ret = cli_error_git();
			else if (!quiet)
				fprintf(stderr, "Switched to a new branch '%s'\n",
					new_branch);
			goto done;
		}

		start = arg1 ? arg1 : "HEAD";
	} else if (detach) {
		start = arg1 ? arg1 : "HEAD";
	} else {
		if ((ret = lookup_branch(&branch, &upstream, repo, arg1)) != 0)
			goto done;

		if (upstream) {
			new_branch = arg1;
			start = git_reference_shorthand(upstream);

			if ((ret = check_branch_name(&refname, new_branch)) != 0)
				goto done;
		} else {
			start = git_reference_name(branch);
			already_on = !was_detached && head &&
				strcmp(git_reference_name(head), start) == 0;
		}
	}

	on_branch = !was_detached && head && refname.size &&
		strcmp(git_reference_name(head), refname.ptr) == 0;

	if ((ret = lookup_commit(&commit, repo, start)) != 0 ||
	    (ret = checkout(repo, commit)) != 0)
		goto done;

	if (new_branch) {
		if (git_str_printf(&log_message, "branch: %s %s",
				reset ? "Reset to" : "Created from",
				upstream ? git_reference_name(upstream) : start) < 0 ||
		    git_reference_create(&branch, repo, refname.ptr,
				git_commit_id(commit), reset,
				log_message.ptr) < 0 ||
		    (upstream && git_branch_set_upstream(branch, start) < 0)) {
			ret = cli_error_git();
			goto done;
		}
	}

	/* The reflog names the commit as it was given. */
	if (detach)
		error = git_annotated_commit_from_revspec(&annotated,
				repo, start) < 0 ? -1 :
			git_repository_set_head_detached_from_annotated(repo,
				annotated);
	else
		error = git_repository_set_head(repo,
			git_reference_name(branch));

	if (error < 0) {
		ret = cli_error_git();
		goto done;
	}

	if (quiet)
		goto done;

	if (!force && (ret = print_local_changes(repo)) != 0)
		goto done;

	if (upstream)
		printf("branch '%s' set up to track '%s'.\n",
			new_branch, start);

	if (was_detached && old_commit &&
	    !git_oid_equal(git_commit_id(old_commit), git_commit_id(commit)))
		print_commit("Previous HEAD position was", old_commit);

	if (detach)
		print_commit("HEAD is now at", commit);
	else if (already_on)
		fprintf(stderr, "Already on '%s'\n",
			git_reference_shorthand(branch));
	else if (reset)
		fprintf(stderr, on_branch ? "Reset branch '%s'\n" :
			"Switched to and reset branch '%s'\n", new_branch);
	else if (new_branch)
		fprintf(stderr, "Switched to a new branch '%s'\n", new_branch);
	else
		fprintf(stderr, "Switched to branch '%s'\n",
			git_reference_shorthand(branch));

done:
	git_annotated_commit_free(annotated);
	git_str_dispose(&log_message);
	git_str_dispose(&refname);
	git_commit_free(old_commit);
	git_commit_free(commit);
	git_reference_free(upstream);
	git_reference_free(branch);
	git_reference_free(head);
	git_repository_free(repo);
	return ret;
}

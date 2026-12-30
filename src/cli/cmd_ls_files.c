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

#define COMMAND_NAME "ls-files"

static int cached, stage, tags, valid_tags, unmerged, nul_terminate;
static char **pathspecs;

static const cli_opt_spec opts[] = {
	CLI_COMMON_OPT,

	{ CLI_OPT_TYPE_SWITCH,    "cached",       0,  &cached,        1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "show the files in the index (the default)" },
	{ CLI_OPT_TYPE_SWITCH,    "stage",       's', &stage,         1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "show the mode, object id and stage" },
	{ CLI_OPT_TYPE_SWITCH,    "unmerged",    'u', &unmerged,      1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "show only unmerged files (implies --stage)" },
	{ CLI_OPT_TYPE_SWITCH,     NULL,         't', &tags,          1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "show a status tag before each file" },
	{ CLI_OPT_TYPE_SWITCH,     NULL,         'v', &valid_tags,    1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "like -t, with lowercase tags for assume-unchanged files" },
	{ CLI_OPT_TYPE_SWITCH,     NULL,         'z', &nul_terminate, 1,
	  CLI_OPT_USAGE_DEFAULT,   NULL,         "end each line with NUL, and don't quote paths" },
	{ CLI_OPT_TYPE_LITERAL },
	{ CLI_OPT_TYPE_ARGS,      "pathspec",     0,  &pathspecs,     0,
	  CLI_OPT_USAGE_DEFAULT,  "pathspec",    "the files to show" },
	{ 0 }
};

static void print_help(void)
{
	cli_opt_usage_fprint(stdout, PROGRAM_NAME, COMMAND_NAME, opts, 0);
	printf("\n");

	printf("Show the files in the index.\n");
	printf("\n");

	printf("Tags (-t and -v):\n");
	printf("    H  cached\n");
	printf("    S  skip-worktree\n");
	printf("    M  unmerged\n");
	printf("\n");

	printf("Options:\n");

	cli_opt_help_fprint(stdout, opts);
}

/*
 * Quotes a path that has control characters, a quote or a backslash, or
 * (with core.quotePath) bytes over 0x7f, in C style with octal escapes.
 */
static int quote_path(git_str *out, const char *path, bool quote_high)
{
	static const char escapes[] = "abtnvfr";
	const unsigned char *p;
	bool quote = false;

	for (p = (const unsigned char *)path; *p && !quote; p++)
		quote = *p < 0x20 || *p == '"' || *p == '\\' ||
			*p == 0x7f || (quote_high && *p >= 0x80);

	if (!quote)
		return git_str_puts(out, path);

	git_str_putc(out, '"');

	for (p = (const unsigned char *)path; *p; p++) {
		if (*p >= '\a' && *p <= '\r')
			git_str_printf(out, "\\%c", escapes[*p - '\a']);
		else if (*p == '"' || *p == '\\')
			git_str_printf(out, "\\%c", *p);
		else if (*p < 0x20 || *p == 0x7f || (quote_high && *p >= 0x80))
			git_str_printf(out, "\\%03o", *p);
		else
			git_str_putc(out, *p);
	}

	git_str_putc(out, '"');
	return git_str_oom(out) ? -1 : 0;
}

/*
 * Writes `path` (relative to the workdir) relative to `prefix`, the
 * folder that the command runs in, with "../" for each folder up.
 */
static int relative_path(git_str *out, const char *path, const char *prefix)
{
	size_t common = 0, i;

	for (i = 0; prefix[i] && prefix[i] == path[i]; i++)
		if (prefix[i] == '/')
			common = i + 1;

	if (!prefix[i] && (path[i] == '/' || !path[i]))
		common = path[i] ? i + 1 : i;

	for (i = common; prefix[i]; i++)
		if (i == common || prefix[i - 1] == '/')
			git_str_puts(out, "../");

	return git_str_puts(out, path + common);
}

/* The folder that the command runs in, relative to the workdir. */
static int get_prefix(git_str *out, git_repository *repo)
{
	int ret;

	if ((ret = cli_resolve_path(out, repo, ".")) != 0)
		return ret;

	if (strcmp(out->ptr, ".") == 0)
		git_str_clear(out);

	while (out->size && out->ptr[out->size - 1] == '/')
		git_str_truncate(out, out->size - 1);

	return 0;
}

static int outside_repository(git_repository *repo, const char *given)
{
	const char *workdir = git_repository_workdir(repo);
	int len = (int)strlen(workdir);

	if (len > 1 && workdir[len - 1] == '/')
		len--;

	fprintf(stderr, "%s: %s: '%s' is outside repository at '%.*s'\n",
		PROGRAM_NAME, given, given, len, workdir);
	return CLI_EXIT_GIT;
}

static int build_pathspec(
	git_pathspec **out,
	git_repository *repo,
	const char *prefix)
{
	git_strarray specs = { 0 };
	git_str *paths = NULL;
	size_t count = 0, i;
	int ret = 0;

	*out = NULL;

	while (pathspecs && pathspecs[count])
		count++;

	if (count == 0 && !*prefix)
		return 0;

	if ((paths = git__calloc(count ? count : 1, sizeof(git_str))) == NULL ||
	    (specs.strings = git__calloc(count ? count : 1, sizeof(char *))) == NULL) {
		ret = cli_error_git();
		goto done;
	}

	if (count == 0) {
		git_str_puts(&paths[0], prefix);
		specs.strings[0] = paths[0].ptr;
		specs.count = 1;
	}

	for (i = 0; i < count; i++) {
		if ((ret = cli_resolve_path(&paths[i], repo, pathspecs[i])) != 0)
			goto done;

		if (strcmp(paths[i].ptr, "..") == 0 ||
		    strncmp(paths[i].ptr, "../", 3) == 0) {
			ret = outside_repository(repo, pathspecs[i]);
			goto done;
		}

		/* A pathspec for the whole workdir matches everything. */
		if (strcmp(paths[i].ptr, ".") == 0 || !paths[i].size)
			goto done;

		specs.strings[specs.count++] = paths[i].ptr;
	}

	if (git_pathspec_new(out, &specs) < 0)
		ret = cli_error_git();

done:
	for (i = 0; paths && i < (count ? count : 1); i++)
		git_str_dispose(&paths[i]);
	git__free(paths);
	git__free(specs.strings);
	return ret;
}

static char entry_tag(const git_index_entry *entry)
{
	char tag;

	if (git_index_entry_stage(entry) > 0)
		tag = 'M';
	else if (entry->flags_extended & GIT_INDEX_ENTRY_SKIP_WORKTREE)
		tag = 'S';
	else
		tag = 'H';

	if (valid_tags && (entry->flags & GIT_INDEX_ENTRY_VALID))
		tag = tag - 'A' + 'a';

	return tag;
}

int cmd_ls_files(int argc, char **argv)
{
	cli_repository_open_options open_opts = { argv + 1, argc - 1 };
	git_repository *repo = NULL;
	git_config *config = NULL;
	git_index *index = NULL;
	git_pathspec *pathspec = NULL;
	const git_index_entry *entry;
	git_str prefix = GIT_STR_INIT, line = GIT_STR_INIT,
		path = GIT_STR_INIT;
	cli_opt invalid_opt;
	int quote_high = 1, ret = 0;
	size_t i;

	if (cli_opt_parse(&invalid_opt, opts, argv + 1, argc - 1, CLI_OPT_PARSE_GNU))
		return cli_opt_usage_error(COMMAND_NAME, opts, &invalid_opt);

	if (cli_opt__show_help) {
		print_help();
		return 0;
	}

	if (unmerged)
		stage = 1;

	if (cli_repository_open(&repo, &open_opts) < 0 ||
	    git_repository_index(&index, repo) < 0 ||
	    git_repository_config_snapshot(&config, repo) < 0) {
		ret = cli_error_git();
		goto done;
	}

	if (git_config_get_bool(&quote_high, config, "core.quotepath") < 0) {
		git_error_clear();
		quote_high = 1;
	}

	if ((ret = get_prefix(&prefix, repo)) != 0 ||
	    (ret = build_pathspec(&pathspec, repo, prefix.ptr)) != 0)
		goto done;

	for (i = 0; i < git_index_entrycount(index); i++) {
		entry = git_index_get_byindex(index, i);

		if (unmerged && git_index_entry_stage(entry) == 0)
			continue;

		if (pathspec && !git_pathspec_matches_path(pathspec,
				GIT_PATHSPEC_USE_CASE, entry->path))
			continue;

		git_str_clear(&line);
		git_str_clear(&path);

		if (tags || valid_tags)
			git_str_printf(&line, "%c ", entry_tag(entry));

		if (stage)
			git_str_printf(&line, "%06o %s %d\t", entry->mode,
				git_oid_tostr_s(&entry->id),
				git_index_entry_stage(entry));

		if (relative_path(&path, entry->path, prefix.ptr) < 0 ||
		    (nul_terminate ? git_str_put(&line, path.ptr, path.size + 1) :
		     (quote_path(&line, path.ptr, quote_high) < 0 ||
		      git_str_putc(&line, '\n') < 0)) ||
		    git_str_oom(&line)) {
			ret = cli_error_git();
			goto done;
		}

		fwrite(line.ptr, 1, line.size, stdout);
	}

done:
	git_str_dispose(&path);
	git_str_dispose(&line);
	git_str_dispose(&prefix);
	git_pathspec_free(pathspec);
	git_config_free(config);
	git_index_free(index);
	git_repository_free(repo);
	return ret;
}

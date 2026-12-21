# Differences from Git

In some instances, the functionality of libgit2 deviates slightly from Git. This can be because of technical limitations when developing a library, licensing limitations when converting functionality from Git to libgit2, or various other reasons.

Repository and Workdir Path Reporting
-------------------------------------

When asking Git for the absolute path of a repository via `git rev-parse --absolute-git-dir`, it will output the path to the ".git" folder without a trailing slash. In contrast to that, the call `git_repository_path(repo)` will return the path with a trailing slash:

```
git rev-parse --absolute-git-dir -> /home/user/projects/libgit2/.git
git_repository_path(repo) -> /home/user/projects/libgit2/.git/
```

The same difference exists when listing worktrees:

```
git worktree list -> /home/user/projects/libgit2
git_repository_workdir(repo) -> /home/user/projects/libgit2/
```

Windows Junction Points
-----------------------

In libgit2, junction points are treated like symbolic links. They're handled specially in `git_win32__file_attribute_to_stat` in `src/win/w32_util.h`. This means that libgit2 tracks the directory itself as a link.

In Git for Windows, junction points are treated like regular directories. This means that Git for Windows tracks the contents of the directory.

Sparse Checkout
---------------

libgit2 reads the sparse checkout patterns in `$GIT_DIR/info/sparse-checkout` when `core.sparseCheckout` and `core.sparseCheckoutCone` are both true. Checkout, reset, merge, cherry-pick, revert and stash then apply the cone as Git does: they don't write files outside it, and they set the "skip worktree" bit on the index entries outside it. Status doesn't report a missing file that has the bit as deleted. The differences from Git are:

* Only cone mode is supported. When the file has patterns that aren't cone patterns, Git falls back to non-cone matching, but libgit2 includes every path. It still keeps the "skip worktree" bits that are already in the index.
* A sparse index (`index.sparse=true`) isn't supported. Operations that read the index fail with `GIT_ENOTSUPPORTED`. Run `git sparse-checkout init --no-sparse-index` to expand the index.
* There is no API to change the patterns, like `git sparse-checkout set`, `add` or `reapply`. Write the file and the configuration, then check out the index with `git_checkout_index` and `GIT_CHECKOUT_SAFE`. Unlike `git sparse-checkout reapply`, this doesn't remove folders outside the cone that contain only tracked files.
* libgit2 doesn't clear the "skip worktree" bit on files it finds in the working directory, as Git does when `sparse.expectFilesOutsideOfPatterns` is false.
* A checkout with `target_directory` writes every file, also those outside the cone.
* With sparse checkout on, Git overwrites an untracked file, or removes an untracked folder, in the cone where the target adds a file. libgit2 refuses, as Git does without sparse checkout.

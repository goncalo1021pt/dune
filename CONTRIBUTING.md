# Contributing to dune

Thanks for contributing! This project follows a strict but simple workflow so that `main` always
has a clean, linear, readable history where every commit is one reviewed change.

## TL;DR

1. Branch off the latest `main`.
2. Open a pull request into `main` — **never push to `main` directly**.
3. **Assign** the PR to someone (yourself, if you're doing the work).
4. **Label** it: at least one type label, plus a language label for each language you touched.
5. **Rebase** onto `main` before merging (no merge commits in your branch).
6. Merge with **Squash and merge** only.

CI enforces the assignee, labels, and rebase rules — a PR that breaks them gets a red check and
can't be merged.

## Local development

Everything goes through `make`. Run `make help` to see all targets.

```sh
make install      # fetch the godot-cpp submodule (the engine only needs g++ and make)
make fmt          # format the code (no formatter configured yet)
make lint         # static checks (C++ warnings are already errors via -Werror)
make test         # doctest suite + both C ABI smoke tests
make build        # CLI binary `dune` + libdune.so
make ci           # everything the `ci` job runs. Do this before pushing
make godot-test   # what the `godot` job runs: build the bridge, check every
                  # GDScript, play a full game headless (needs scons + Godot 4.6)
```

CI runs two jobs on every PR: `ci` (engine) and `godot` (frontend). Both must pass.

After changing a header's layout (fields on `Event`, `DecisionRequest`, …), run `make re`:
stale object files link into a binary that corrupts memory (see `CLAUDE.md`).

## Branches

- `main` is protected. The only way code reaches it is through a pull request.
- Create a branch per change, named `<type>/<short-description>`, for example:
  `feature/user-login`, `fix/crash-on-empty-input`, `docs/setup-guide`, `ci/cache-deps`.
- Keep branches short-lived and focused on one thing.

## Keeping your branch up to date (rebase, don't merge)

Your branch must contain the latest `main` and must not contain merge commits. Update it with a
rebase, never by merging `main` into it:

```sh
git fetch origin
git rebase origin/main
# fix any conflicts, then: git add <files> && git rebase --continue
git push --force-with-lease
```

Use `--force-with-lease` (not `--force`): it refuses to overwrite the remote branch if someone
else pushed to it since you last fetched.

**On GitHub, use "Update with rebase", not "Update branch".** When a PR is behind `main`, the
**Update branch** button adds a merge commit to your branch, which the `pr-rules` check rejects
("Branch contains merge commits"). Open the button's dropdown arrow and pick **Update with
rebase** instead, or rebase locally as shown above.

Why: history in `main` stays linear, and the PR is tested against the code it will actually land
on. GitHub also requires the branch to be up to date before the merge button becomes available.

## Pull requests

Every PR must:

- **Target `main`.**
- **Have an assignee.** Always. The assignee is the person responsible for getting the PR merged
  (usually the author). Unassigned PRs fail the `pr-rules` check.
- **Be labelled correctly** (see below). PRs without a type label fail the `pr-rules` check.
- **Pass CI** (`make ci`).
- **Have a [Conventional Commits](https://www.conventionalcommits.org/) title** (checked by
  `pr-rules`) — see below.

### PR title format

The PR title becomes the single commit message on `main` after the squash, so it must follow
Conventional Commits:

```
<type>(<optional scope>): <short description in the imperative>
```

| Type | For |
|---|---|
| `feat` | a new feature |
| `fix` | a bug fix |
| `docs` | documentation only |
| `ci` | CI/CD and workflow changes |
| `build` | build system, Makefile, dependencies |
| `refactor` | code change that neither fixes a bug nor adds a feature |
| `perf` | performance improvement |
| `test` | adding or fixing tests |
| `style` | formatting, no code change |
| `chore` | maintenance that fits nothing above |
| `revert` | reverting a previous change |

Add `!` after the type/scope for breaking changes. Examples:

- `feat: add login rate limiting`
- `fix(api): return 400 on empty body`
- `ci: cache dependencies between runs`
- `feat(auth)!: drop support for API keys`

## Secrets

Secret scanning with push protection is enabled: a push containing something that looks like an
API key, token or password is rejected. Keep secrets in environment variables or GitHub Actions
secrets, never in the code. If a push is blocked by mistake, GitHub's error message explains how
to review it.

## Labels

### Type labels — at least one is required

| Label | Use when the PR… |
|---|---|
| `bug` | fixes something that was broken |
| `enhancement` | adds a new feature or improves an existing one |
| `documentation` | adds or changes documentation |
| `ci` | touches CI/CD, GitHub workflows, the Makefile, or build tooling |

A PR can have more than one (e.g. a feature that also updates the docs → `enhancement` +
`documentation`).

### Language labels — one for each language the PR changes

- `c++`: engine (`srcs/`, `includes/`, `tests/*.cpp`) and the GDExtension bridge (`gdextension/`)
- `c`: the C ABI smoke tests (`tests/*.c`)
- `gdscript`: the Godot frontend (`godot/`)
- `python`: tooling (`tools/`)

## Merging

- The only merge method enabled is **Squash and merge**. Your whole branch becomes a single commit
  on `main`, titled with the PR title.
- Before merging, check: branch rebased on `main`, CI green, assignee set, labels set.
- The branch is deleted automatically after merge.

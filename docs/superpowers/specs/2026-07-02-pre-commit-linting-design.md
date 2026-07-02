# Pre-commit Linting Design

## Overview

Add automated C/H source linting to AuraNode using `pre-commit` + `clang-format`, wired as a Git pre-commit hook so every commit is verified before it is created.

## Goals

- Block commits that contain unformatted C/H source.
- Provide a single command (`pre-commit run --all-files`) to lint the whole tree.
- Enforce the Linux Kernel Coding Style on all C/H source files.
- Document how contributors install and use the hook.

## Choices made

| Decision | Option selected | Rationale |
|----------|-----------------|-----------|
| Lint engine | `clang-format` | Deterministic, fast, widely used, integrated with `pre-commit`. |
| Hook framework | `pre-commit` (Python) | Self-installing, cross-platform, easy to extend with additional hooks later. |
| Base style | Linux Kernel Coding Style | The user explicitly requested a famous, well-known style; Linux Kernel style is the most widely recognized C coding standard in open-source systems programming. |

Alternatives considered:

1. **pre-commit + `checkpatch.pl`** — matches the Linux Kernel style the user mentioned, but it requires a copy of `checkpatch.pl` and a Perl environment; rules are also noisier for a small ESP-IDF project.
2. **Native Git hook + `checkpatch.pl`** — simpler in one sense, but hooks in `.git/hooks/` are not committed; contributors must remember to run an installer.
3. **pre-commit + `clang-format`** — selected; deterministic formatting, easy to install (`pip install pre-commit`), and the style file is committed with the repo.

## Components

### `.clang-format`

A YAML style file checked into the repository root. It configures `clang-format` to follow the Linux Kernel Coding Style:

- Tab indentation (display width 8)
- K&R braces (`Attach`)
- 80 column limit
- No space after function names before parentheses
- Pointer alignment to the right (`int *p`)
- C-style cast spacing
- Sort includes (project headers before system headers)

### `.pre-commit-config.yaml`

Registers the `clang-format` hook from the `pre-commit/mirrors-clang-format` mirror. Configured to run on all `.c` and `.h` files and to fail if formatting is required.

### `README.md` / `CLAUDE.md` updates

Add a "Contributing" or "Code style" section explaining:

- How to install `pre-commit` (`pip install pre-commit` or use the project virtual environment).
- How to install the hook (`pre-commit install`).
- How to run lint manually (`pre-commit run --all-files`).
- How to apply formatting to staged files (`pre-commit run clang-format`).

## Data flow / workflow

1. Contributor edits a C/H file.
2. `git add <file>`.
3. `git commit` triggers the `pre-commit` hook.
4. `pre-commit` runs `clang-format --dry-run --Werror` on staged files.
5. If a file is not formatted, the commit is blocked and `clang-format` prints a diff.
6. Contributor runs `pre-commit run` to auto-fix the file, then re-stages and commits.

## Error handling

- If `clang-format` is not installed, `pre-commit` downloads the pinned version automatically.
- If a contributor commits with `--no-verify`, the hook is bypassed; this is the standard Git escape hatch and is not blocked.
- CI-style manual runs (`pre-commit run --all-files`) can be added to a future CI pipeline.

## Impact on existing code

The first `pre-commit run --all-files` will reformat `main/auranode_main.c`, `main/scd41.c`, and `main/scd41.h` from 4-space indentation to tab indentation and enforce the 80-column limit. This will be a sizeable formatting-only commit titled "style: apply Linux Kernel coding style".

## Scope

This design covers C/H source files only. Python files (`pytest_auranode.py`) and Markdown documentation are out of scope for this change but can be added later with additional `pre-commit` hooks.

## Success criteria

- `pre-commit install` succeeds on a fresh clone.
- `pre-commit run --all-files` passes after the initial formatting commit.
- Intentionally mis-formatted C code is rejected by `git commit`.

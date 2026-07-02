# Pre-commit Linting Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add `pre-commit` + `clang-format` to AuraNode so every `git commit` is linted against the Linux Kernel Coding Style.

**Architecture:** A committed `.pre-commit-config.yaml` installs a pinned `clang-format` hook. A committed `.clang-format` file encodes the Linux Kernel style. The first run reformats the existing C/H files; subsequent runs block commits with style violations.

**Tech Stack:** `pre-commit` (Python), `mirrors-clang-format` (pre-commit mirror), `clang-format`.

## Global Constraints

- Target chip: **ESP32-C3** (does not affect linting, but project is ESP-IDF v6.0.2).
- Style: **Linux Kernel Coding Style** — tab indentation (display width 8), 80-column limit, K&R braces, no space after function names, pointer alignment right (`int *p`).
- All new files live in the repository root unless noted.
- Every task ends with a commit.
- Do not modify firmware behavior; formatting changes must be purely cosmetic.

---

### Task 1: Add `.clang-format` for Linux Kernel style

**Files:**
- Create: `.clang-format`

**Interfaces:**
- Consumes: nothing
- Produces: `.clang-format` style file used by `clang-format` and the pre-commit hook.

- [ ] **Step 1: Create `.clang-format`**

```yaml
# AuraNode C/H code style: Linux Kernel Coding Style approximation
# https://www.kernel.org/doc/html/latest/process/coding-style.html
BasedOnStyle: LLVM
UseTab: Always
TabWidth: 8
IndentWidth: 8
ColumnLimit: 80
BreakBeforeBraces: Linux
AllowShortIfStatementsOnASingleLine: false
AllowShortLoopsOnASingleLine: false
AllowShortFunctionsOnASingleLine: false
AllowShortBlocksOnASingleLine: false
IndentCaseLabels: false
SpaceBeforeParens: ControlStatementsExceptForEachMacros
SpaceAfterCStyleCast: false
PointerAlignment: Right
SortIncludes: true
IncludeBlocks: Regroup
IncludeCategories:
  - Regex: '^"'
    Priority: 1
  - Regex: '^<'
    Priority: 2
AlignAfterOpenBracket: Align
AlignConsecutiveMacros: true
AlignEscapedNewlines: Left
KeepEmptyLinesAtTheStartOfBlocks: false
MaxEmptyLinesToKeep: 1
```

- [ ] **Step 2: Verify `clang-format` can read the file**

Run: `clang-format --version`  
Expected: version `18.x` or newer is installed; if not, install `clang-format` via the system package manager before continuing.

Run: `clang-format --dump-config --style=file`  
Expected: prints the merged config without errors.

- [ ] **Step 3: Commit**

```bash
git add .clang-format
git commit -m "style: add Linux Kernel style clang-format configuration

Add .clang-format enforcing tab indentation, 80-column limit and
K&R braces per the Linux Kernel Coding Style.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 2: Add `.pre-commit-config.yaml`

**Files:**
- Create: `.pre-commit-config.yaml`

**Interfaces:**
- Consumes: `.clang-format` from Task 1
- Produces: `.pre-commit-config.yaml` used by `pre-commit install`

- [ ] **Step 1: Create `.pre-commit-config.yaml`**

```yaml
# See https://pre-commit.com for more information
# See https://pre-commit.com/hooks.html for more hooks
repos:
  - repo: https://github.com/pre-commit/mirrors-clang-format
    rev: v19.1.6
    hooks:
      - id: clang-format
        types_or: [c, c++]
```

- [ ] **Step 2: Install pre-commit**

Run: `pip install pre-commit==4.0.1`  
Expected: `pre-commit --version` prints `4.0.1`.

- [ ] **Step 3: Install the Git hook**

Run: `pre-commit install`  
Expected: output shows `pre-commit installed at .git/hooks/pre-commit`.

- [ ] **Step 4: Verify the hook runs on demand**

Run: `pre-commit run --all-files`  
Expected: `clang-format` runs against the three C/H files and fails because they are not yet formatted. The command output shows files that need formatting.

- [ ] **Step 5: Commit the config**

```bash
git add .pre-commit-config.yaml
git commit -m "build: add pre-commit configuration with clang-format hook

Add .pre-commit-config.yaml using mirrors-clang-format v19.1.6.
Running pre-commit install wires the hook into .git/hooks/pre-commit.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 3: Format existing C/H source files

**Files:**
- Modify: `main/auranode_main.c`
- Modify: `main/scd41.c`
- Modify: `main/scd41.h`

**Interfaces:**
- Consumes: `.clang-format` and `.pre-commit-config.yaml` from Tasks 1–2
- Produces: formatted source files that pass the hook

- [ ] **Step 1: Apply formatting**

Run: `pre-commit run --all-files`  
Expected: the hook modifies `main/auranode_main.c`, `main/scd41.c`, and `main/scd41.h`.

- [ ] **Step 2: Inspect the diff**

Run: `git diff -- main/`  
Expected: only whitespace, line breaks, and include order changes; no logic changes. If any non-cosmetic change appears, revert and investigate.

- [ ] **Step 3: Verify the hook now passes**

Run: `pre-commit run --all-files`  
Expected: `Passed` for `clang-format`.

- [ ] **Step 4: Build the project**

Run:
```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py build
```
Expected: build completes successfully; formatting must not break compilation.

- [ ] **Step 5: Commit**

```bash
git add main/auranode_main.c main/scd41.c main/scd41.h
git commit -m "style: apply Linux Kernel coding style to source files

Reformat main/*.c and main/*.h with clang-format using the Linux
Kernel style configuration. No functional changes.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 4: Document the linting workflow

**Files:**
- Modify: `README.md`
- Modify: `CLAUDE.md`

**Interfaces:**
- Consumes: `.pre-commit-config.yaml` and `.clang-format` from Tasks 1–2
- Produces: updated contributor documentation

- [ ] **Step 1: Update `README.md`**

Add a new section after the build instructions:

```markdown
## Code style

AuraNode follows the Linux Kernel Coding Style for C source files. Formatting is enforced by `clang-format` via `pre-commit`.

Install the hook once:

```bash
pip install pre-commit
pre-commit install
```

Lint all files manually:

```bash
pre-commit run --all-files
```

The hook will block any commit that introduces unformatted C/H code.
```

- [ ] **Step 2: Update `CLAUDE.md`**

Add a short note in the "Common commands" or "Code architecture" section:

```markdown
## Code style

- C/H files are formatted with `clang-format` using the Linux Kernel Coding Style.
- Install the pre-commit hook with `pre-commit install`.
- Run `pre-commit run --all-files` to lint the entire tree.
```

- [ ] **Step 3: Commit**

```bash
git add README.md CLAUDE.md
git commit -m "docs: document pre-commit and Linux Kernel style workflow

Update README.md and CLAUDE.md with installation and usage instructions
for the pre-commit clang-format hook.

Co-Authored-By: Claude <noreply@anthropic.com>"
```

---

### Task 5: Verify the hook blocks bad commits

**Files:**
- Modify: `main/auranode_main.c` (temporary, reverted)

**Interfaces:**
- Consumes: installed pre-commit hook from Task 2
- Produces: confidence that the hook works

- [ ] **Step 1: Introduce a deliberate style violation**

Edit `main/auranode_main.c` to break formatting, e.g. convert one indentation block from tab back to 4 spaces, or add a line longer than 80 columns.

- [ ] **Step 2: Stage and attempt to commit**

```bash
git add main/auranode_main.c
git commit -m "test: deliberately bad style"
```

Expected: commit fails with a `clang-format` error/diff.

- [ ] **Step 3: Restore the file**

Run: `git checkout -- main/auranode_main.c`  
Expected: file is restored to the formatted version.

Run: `pre-commit run --all-files`  
Expected: passes.

- [ ] **Step 4: No commit needed**

This task is verification only; do not commit the temporary violation.

---

## Self-Review

- **Spec coverage:**
  - Linux Kernel Coding Style → Task 1 `.clang-format`.
  - `pre-commit` hook integration → Task 2 `.pre-commit-config.yaml` + `pre-commit install`.
  - Existing code formatting → Task 3.
  - Contributor documentation → Task 4.
  - Verification that hook blocks bad commits → Task 5.
- **Placeholder scan:** no TBD/TODO/fill-in details.
- **Type consistency:** not applicable; this plan only touches configuration and formatting.

## Execution Handoff

**Plan complete and saved to `docs/superpowers/plans/2026-07-02-pre-commit-linting.md`. Two execution options:**

**1. Subagent-Driven (recommended)** — I dispatch a fresh subagent per task, review between tasks, fast iteration.

**2. Inline Execution** — Execute tasks in this session using `executing-plans`, batch execution with checkpoints.

Which approach?

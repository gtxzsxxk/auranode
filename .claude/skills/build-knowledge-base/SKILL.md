---
name: build-knowledge-base
description: Use when onboarding to a repository and the team needs a consolidated, LLM-readable knowledge base in the repo; dispatch parallel agents per directory/archive/doc bundle to avoid mixing heterogeneous contexts.
---

# Build Knowledge Base

## Overview

Turn scattered project documentation into a structured, LLM-readable knowledge base. Extract compressed archives, scan source and docs, synthesize the findings into `docs/`, and keep `CLAUDE.md` as a living summary with cross-references.

## When to Use

- There is no single place that explains the project’s purpose, architecture, and important business context.
- `CLAUDE.md` exists but is missing links to detailed docs or background extracted from files.
- You are about to make changes and need to verify whether the change affects documented behavior, APIs, or hardware assumptions.

## When NOT to Use

- The repo already has a complete, well-maintained knowledge base and `CLAUDE.md` is up to date.
- The only docs are a single README and a few small markdown files — just read them directly.
- You are asked to modify source code without first understanding context.

## Core Pattern

1. **Scan** the repo for all documentation and information sources.
2. **Extract** every archive into a temporary `temp_docs/` directory (never commit this).
3. **Dispatch** one agent per distinct source or directory so heterogeneous contexts don't collide.
4. **Read** the repo structure and extracted contents in parallel.
5. **Synthesize** a knowledge base under `docs/`:
   - `docs/knowledge-base/` (or a single `docs/knowledge-base.md` for small projects).
   - Preserve links back to original files and archives.
6. **Update** `CLAUDE.md` with an integrated summary.
7. **Add** a maintenance note to `CLAUDE.md` requiring knowledge-base review before commits.

## Parallel Agent Strategy

When the repo contains heterogeneous information sources — source code, hardware datasheets, vendor example archives, framework documentation, or multiple sub-repositories — dispatch a separate agent for each source rather than reading everything in one context.

Why:

- Prevents unrelated details (e.g., OLED font tables vs. SCD40 I2C commands) from competing for context.
- Lets each agent specialize on one domain and return a focused, structured summary.
- Makes it safe to run slow operations (archive extraction, large PDF/datasheet reads) concurrently.

Default split:

- One agent per top-level code/component directory.
- One agent per hardware/vendor archive or datasheet folder.
- One agent per framework/SDK documentation bundle.
- One integration agent to merge the summaries into `docs/` and `CLAUDE.md`.

## Quick Reference

| Step | Tool / Command | Output |
|---|---|---|
| Find archives | `find . -type f \( -iname '*.zip' -o -iname '*.rar' -o -iname '*.tar*' -o -iname '*.7z' \)` | List of archives |
| Extract archives | `unzip`, `7z x`, `tar -xf`, or a short Python script using `zipfile`, `rarfile`, `py7zr` | `temp_docs/` |
| Dispatch agents | `Agent` tool (one per directory/archive/doc bundle) | Structured per-source summaries |
| Scan structure | `find`, `tree`, read `README.md`, `CLAUDE.md`, `CMakeLists.txt`, etc. | Directory tree + key files |
| Build knowledge base | Write markdown under `docs/` | `docs/knowledge-base/` or `docs/knowledge-base.md` |
| Update summary | Edit `CLAUDE.md` | Integrated overview with links |

## Implementation

### 1. Locate documentation

Search the repo recursively for readable docs and archives:

```bash
# Text / markdown docs
find . -maxdepth 3 -type f \( -name '*.md' -o -name '*.rst' -o -name '*.txt' \)

# Archives
find . -type f \( -iname '*.zip' -o -iname '*.rar' -o -iname '*.tar*' -o -iname '*.7z' \)
```

Also read build/config files (`CMakeLists.txt`, `package.json`, `pyproject.toml`, `sdkconfig`, etc.) because they encode architecture and dependencies.

### 2. Extract archives to a temp directory

Create `temp_docs/` outside the repo or in a system temp path. Do **not** extract archives directly into `docs/` — that pollutes the committed documentation tree.

```bash
mkdir -p /tmp/temp_docs
7z x docs/some-archive.rar -o/tmp/temp_docs/some-archive/
```

If `unrar` is unavailable, `7z` usually handles `.rar`. For a portable fallback, use a short Python script with `py7zr`, `zipfile`, or `rarfile`.

### 3. Dispatch parallel agents

After extraction, fan out one agent per isolated information source. Give each agent:

- The exact paths it owns.
- A uniform output schema (project overview, directory tree, business logic, APIs/data structures, references).
- A constraint to read only its assigned paths and not modify files.

Then run them concurrently. When they return, merge their structured outputs into the final knowledge base.

Example split for a firmware project:

```text
Agent A: main/ + CMakeLists.txt + sdkconfig         → code structure & build config
Agent B: docs/SCD40模块资料/                          → SCD40 sensor background, I2C protocol, key registers
Agent C: docs/1.3寸OLED显示屏模块资料V2.0/             → OLED wiring, SPI/I2C examples, controller commands
Agent D: docs/esp_doc/                              → ESP-IDF APIs and configuration relevant to the project
```

For source-only repositories, split by top-level directories or components instead of by file type.

### 4. Read and synthesize

For each doc source returned by the parallel agents, extract:

- **Project overview**: what the project does and why.
- **Core directory tree**: the high-level layout and what each top-level directory contains.
- **Business logic summary**: domain concepts, workflows, and constraints.
- **Core APIs / data structures**: important functions, classes, protocols, registers, message formats.
- **Business background from docs/archives**: hardware datasheets, vendor examples, protocol specifications.
- **References**: links to the original files, page numbers, or archive paths so future agents can read the full source.

Write the synthesis into `docs/`:

```
docs/
  knowledge-base.md          # single-file summary for small projects
  # OR
  knowledge-base/
    overview.md
    architecture.md
    hardware.md
    api-data-structures.md
```

### 5. Update CLAUDE.md

Prepend or insert a **Knowledge Base** section into `CLAUDE.md` containing:

- A short project overview.
- The core directory tree.
- Business logic summary.
- Core APIs / data structures.
- Important business context extracted from docs/archives.
- Links to the detailed docs in `docs/`.

Then add this maintenance rule:

```markdown
## Knowledge base maintenance

Before committing any project change, review whether it modifies the project's knowledge base (domain concepts, APIs, data structures, hardware assumptions, or build/configuration behavior). If it does, update the corresponding sections in `docs/` and `CLAUDE.md`.
```

### 6. Clean up temp files

Remove `temp_docs/` after synthesis. It is a scratch workspace, not part of the repo.

```bash
rm -rf /tmp/temp_docs
```

## Common Mistakes

| Mistake | Why it hurts | Fix |
|---|---|---|
| Reading everything in one agent context | Unrelated domains (code, datasheets, vendor examples) overload context and reduce summary quality. | Dispatch one agent per source/directory and merge their outputs. |
| Extracting archives into `docs/` | Pollutes the repo with generated files and duplicates originals. | Extract to `temp_docs/` only. |
| Skipping archives because they are binaries | Archives often contain the most important reference material (datasheets, example code). | Always extract and scan. |
| Copying raw doc text without synthesis | Future agents still have to read everything. | Summarize and link. |
| Forgetting to add references | Claims about hardware or protocols become unverifiable. | Always cite the source file/archive. |
| Updating `CLAUDE.md` without `docs/` | Large synthesized content bloats `CLAUDE.md`; detailed context should live in `docs/`. | Put detailed context in `docs/`, keep `CLAUDE.md` as an index/summary. |
| Omitting the maintenance note | The knowledge base rots as soon as code changes. | Always add the pre-commit review rule. |

## Red Flags — STOP and Reconsider

- You are reading a code directory, a hardware datasheet archive, and framework docs in the same agent context.
- You are about to add `temp_docs/` to the repo or commit extracted files.
- You read an archive path but did not extract it.
- `CLAUDE.md` now contains pages of copied datasheet text.
- You changed source code without checking whether `docs/` or `CLAUDE.md` need updating.

**All of these mean: step back and apply the knowledge-base pattern correctly.**

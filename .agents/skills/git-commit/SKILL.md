---
name: git-commit
description: Prepare validated commit messages and create requested local Git commits for fragmentoy.
---

# Git Commit

Use the actual Git diff to describe the change. Keep any existing staged and unstaged work outside the requested scope.

Before proposing or creating a commit:

1. Inspect `git status` and the complete staged diff with `git diff --cached`.
2. If nothing is staged and the requested workflow requires determining what to commit, inspect `git diff`.
3. Inspect `git log --oneline -20` for established terminology and commit conventions.
4. Understand the logical purpose of the change and derive the message from the actual diff.

Review CMake and dependency changes, including submodule pointers, for unintended changes. Keep build
outputs and generated files out of commits. Review resource changes together with their provenance and license information.

## Required commit message format

Every commit message produced by this skill must use this structure unless the user explicitly requests another format:

```text
Concise imperative summary

Explanatory body describing what changed and the important context supported by the repository state.
Continue on additional wrapped lines when needed, without blank lines inside the body.
```

The format is mandatory:

- line 1 is the summary;
- line 2 is the only blank separator line;
- the body starts on line 3 and is required;
- no blank lines are allowed inside the body;
- no line may exceed 120 characters.

A one-line commit message is not an acceptable default, even for a small change. A small change may have a short
body, but it must still add useful information beyond the summary.

### Summary

Write a concise, imperative summary of the conceptual change. Use verbs such as `Add`, `Fix`, `Move`, `Replace`,
`Refactor`, or `Support` when appropriate.

The summary should:

- describe the logical change, for example `Fix shader compilation diagnostics`;
- normally be around 50 characters when practical;
- never exceed 120 characters;
- prioritize clarity over making the summary artificially short;
- use established project terminology;
- not end with a period;
- avoid vague wording such as `Update code`, `Fix stuff`, `Changes`, `Refactoring`, or `Misc fixes`.

### Body

The body must explain the change at a level useful to a future developer reading Git history. Include, when
applicable and supported by the diff or repository context:

- what changed conceptually;
- which behavior or responsibility changed;
- why the change was needed;
- important implementation or design choices not obvious from the summary;
- relevant constraints, compatibility considerations, or consequences.

For substantial changes, two to five concise sentences is a useful baseline. Use more when the change genuinely
needs more explanation. Wrap prose across multiple lines as needed, but keep it as one continuous body block with no
blank lines.

Do not pad the body, mechanically enumerate files, narrate implementation line by line, repeat the summary, or invent
motivation. Do not mention Codex, ChatGPT, AI, prompts, agents, or the user unless they are genuinely part of the
committed product.

## Repository history

Use recent history to identify genuine conventions such as language, capitalization, component terminology, and
consistently used prefixes or scopes. Historical terseness, one-line messages, and missing bodies are not quality
standards and must not override this skill.

Do not introduce Conventional Commits unless the repository already uses them consistently or repository
instructions require them.

## Mandatory validation before commit

Before every commit created by this skill:

1. Write the complete intended commit message to a temporary UTF-8 text file.
2. Run from the repository root:

```bash
python3 .agents/skills/git-commit/scripts/check_commit_message.py <message-file>
```

3. If validation fails, revise the message and run the validator again.
4. Do not run `git commit` until validation succeeds.
5. Commit the exact validated file with:

```bash
git commit -F <message-file>
```

6. Remove the temporary message file afterward.

Do not use `git commit -m` for commits created by this skill. In particular, do not use multiple `-m` arguments. Git
treats separate `-m` arguments as separate paragraphs and can introduce unwanted blank lines. Preparing one message
file, validating that exact file, and committing it with `-F` is the required path.

The validator enforces the project-specific message shape: exactly one blank separator after the summary, a non-empty
body, no blank lines inside the body, and a 120-character maximum for every line.

## Logical commits and safety

If the diff contains unrelated logical changes, say they should be split. When explicitly asked to commit, make separate
logical commits when that can be done safely and validate each commit message independently.

Do not modify source files merely to tidy a commit. Create a local commit only when explicitly requested. Do not amend
or rewrite existing commits unless explicitly requested. Do not perform unrelated Git operations. This skill is strictly
for local commits; `git push` is outside its scope.

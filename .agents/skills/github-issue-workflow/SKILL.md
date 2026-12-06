---
name: github-issue-workflow
description: Mandatory per-issue implementation, validation, commit and closure workflow for GitHub issues. Use when asked to implement, resolve, execute or continue implementing one or more issues. Do not use for ordinary development, issue creation or read-only issue analysis.
---

# GitHub Issue Execution Workflow

## Execution protocol

Process issues sequentially, respecting dependencies. For each issue:

1. Read the issue and its comments. Establish its scope and acceptance criteria.
2. Implement the requested changes.
3. Complete the relevant build, tests, review and acceptance checks required by AGENTS.md and the issue.
4. Immediately commit only the changes belonging to this issue. Load and follow the
   [git-commit skill](../git-commit/SKILL.md), including its mandatory commit-message validation.
5. Immediately close the corresponding GitHub issue as completed, referencing the commit hash
   in a closing comment. Use the available GitHub CLI or authorized GitHub connector.
6. Verify on GitHub that the issue is closed.
7. Only then begin implementing the next issue.

## Mandatory constraints

- Treat each issue as an independent unit of work. Each successfully completed issue must
  have its own commit or set of commits. Never combine changes for multiple issues in one commit.
- Never batch commits or issue closures. Never defer them until the end of a task list,
  milestone, execution session, or final batch review.
- As soon as per-issue validation succeeds, the next actions are the commit and issue closure,
  not more implementation, additional optional review, or waiting for other tasks.
- Perform required review and validation per issue. Any later integrated milestone checks
  do not replace or postpone per-issue completion.
- Do not ask for additional user confirmation to commit or close a successfully completed issue.
  A request to implement GitHub issues authorizes those scoped operations unless the user
  explicitly instructs otherwise. Respect tool permissions and required approval mechanisms.
- Preserve unrelated staged and unstaged changes. Do not commit or overwrite them.
- If implementation or required validation cannot succeed, leave the issue open and report
  the blocker. Do not claim success for failed or unexecuted checks.
- If committing or closing an issue fails, attempt to resolve the failure immediately.
  If the GitHub CLI is unavailable, try an authorized GitHub connector if available.
  If finalization remains blocked, report the exact failure and stop the issue sequence;
  do not silently defer finalization or start another issue.
- Do not push unless separately authorized. If the commit is local-only, identify it as such
  in the closing comment; do not claim the changes are already available on GitHub.

## Subagent orchestration

The orchestrating agent owns the entire issue lifecycle and must enforce the same rules for
delegated work. Implementation and required verification may be delegated, but the orchestrator
must immediately ensure the commit and verified issue closure after successful validation.
Do not wait for unrelated subagents or delegate implementation of the next issue before
finalizing the current one.

## Definition of Done

An issue is DONE only when its implementation is complete, required validation has passed,
its changes are committed, and its GitHub issue is closed with closure verified.

Committing and closing an issue are integral parts of its execution, not deferred housekeeping.
Immediately finalize each successfully validated issue before continuing with other work.

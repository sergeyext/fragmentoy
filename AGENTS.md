# Agent instructions

## Read first

Use CLion MCP when possible.

Read `ARCHITECTURE.md` and the relevant existing code before changing anything. Treat the architecture as the project contract. Do not duplicate it in other documents. If a task conflicts with it, identify the conflict before changing the design.

## Implementation rules

- Keep the application small. Implement the requested behavior and necessary supporting changes only. No speculative features, engine abstractions, ECS, RHI, plugin systems, service locators or generic event buses.
- Apply SOLID and Clean Architecture pragmatically: cohesive responsibilities, explicit dependencies, narrow interfaces at real boundaries, domain independence from UI/GL/I/O. Prefer composition and value types. Do not create interfaces, factories or inheritance hierarchies without a concrete need.
- Apply DRY to shared knowledge and invariants, especially the Shadertoy contract, shader generation and GPU ownership. Do not merge unrelated code merely because it looks similar.
- Use modern, portable C++20 and RAII. Avoid owning raw pointers, implicit global mutable state and hidden lifetime dependencies. Keep headers self-contained. Prefer clear names and straightforward control flow; comments explain non-obvious reasons and invariants.
- Keep OpenGL calls in rendering/platform integration code, not project logic or UI widgets. Do not change the supported GL/GLSL versions, shader contract, asset format or dependency boundaries casually.
- Use target-based CMake and pinned dependency revisions. Keep builds out of the source tree. Do not add dependencies, change toolchains or update unrelated libraries without justification and approval.
- Use [the C++ style guide](doc/CPP_STYLE.md) for first-party C and C++. Make small, reviewable changes.
  Keep formatting changes scoped to the work and preserve generated/vendor code, user changes, and other agents' work.

## Agent coordination

The lead owns architecture, shared contracts, task decomposition and integration. Each task should specify scope, files/ownership where useful, dependencies and observable acceptance criteria. Parallel tasks must not independently modify the same shared contract. Implementers escalate contract changes instead of inventing alternatives. Review changes against requirements and actual behavior, not only style.

Write agent handoffs in English and keep the complete specification in the handoff. Use in-session tasks for subagents. When the user requests a GitHub Issues handoff for an external coder, use `[agent] <short task name>` and apply `agent-task` plus `architecture` for architectural work. Keep temporary task notes outside tracked sources.

When assigning a milestone to multiple agents, name one owner for each shared fixture, test file and CMake change. Give QA the milestone’s observable acceptance criteria so it can verify the integrated result.

Delegate rendering tasks to graphics-developer, application tasks to application-developer, browser extension tasks to browser-extension-developer, and independent verification to qa-engineer. Spawn agents only when useful. The lead owns architecture, review and integration.

## GitHub access

Run `gh` commands that access GitHub outside the sandbox from the first attempt, using the available escalation
mechanism. If elevated `gh` access is unavailable, use the authorized GitHub connector when it supports the required
operation.

## GitHub issue execution

When tasked with implementing or resolving one or more GitHub issues, load and follow
[the github-issue-workflow skill](.agents/skills/github-issue-workflow/SKILL.md) before starting implementation.
Its per-issue completion protocol is mandatory, including for work delegated to subagents.
This instruction does not apply to ordinary development tasks, issue creation or read-only issue analysis.

## Verification and completion

Run the full CTest suite, MCP tests, and Xvfb commands outside the sandbox from the first attempt using the
available escalation mechanism. The full suite includes MCP tests that bind localhost.

Use the repository's existing build/test commands or presets. If none exist, use an out-of-source CMake build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

- Build affected targets and run relevant tests before reporting completion. Add focused regression tests for new logic and bug fixes; keep CPU tests independent of graphics drivers.
- For rendering changes, run relevant GPU smoke tests when a context is available. Verify visual behavior or pixel readback as appropriate; compilation alone is not proof of correct rendering.
- Fix failures introduced by the task. Never weaken tests, hide warnings/errors or report unexecuted checks as passing. Distinguish passed, failed and not run; explain blockers.
- Inspect the final diff for scope, dependency violations, resource lifetime and accidental changes. Do not commit, push or overwrite unrelated work unless requested.
- Keep the completion report short: implemented behavior, tests actually run and any remaining issues or decisions requiring review. Update architecture only when an approved architectural decision changes it.

## Token efficiency

- Minimize tool output and context consumption.
- Redirect verbose build, configuration, test, and application output to local log files.
- On success, report only a concise summary and exit status.
- On failure, inspect only relevant diagnostics and limited surrounding context. Preserve full logs for targeted investigation.
- Never dump entire log files, generated files, shader dumps, or third-party source trees into the context.
- Use targeted searches and read only relevant portions of source files.
- Prefer `git diff --stat` before inspecting individual diffs.
- Avoid repeatedly reading unchanged files or rerunning successful commands without a specific reason.
- Prefer automated tests over manual UI interaction and screenshot inspection.
- Do not reduce test coverage or suppress relevant diagnostics to save tokens.
- Keep implementation changes and final reports minimal.

## Reference documentation

- `ARCHITECTURE.md` — authoritative architecture and project requirements. Read before making architectural or implementation decisions.
- `doc/SHADERTOY_COMPATIBILITY.md` — reference for Shadertoy runtime behavior, compatibility requirements, edge cases, and test scenarios. Consult relevant sections when implementing, modifying, reviewing, or testing Shadertoy-related functionality.
- `doc/SHADERTOY_REFERENCE_ADDENDUM.md` — supplementary
    Shadertoy API, uniform, asset and compatibility details.
    Consult when relevant to the current task.

Treat unverified behavior in reference documentation as hypotheses, not requirements. Report conflicts with the architecture before proceeding.

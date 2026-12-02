---
name: tdd
description: Implement testable behavior and fix regressions test-first using Google Test and CTest; covers C++ project logic, persistence, input, and OpenGL rendering contracts.
---
# Test-driven development

Follow AGENTS.md and ARCHITECTURE.md. Use observable behavior as the test contract. Lead's task and acceptance criteria authorize test boundaries; ask Lead only when a meaningful contract is unresolved. Do not invent Shadertoy semantics.

## Development loop

1. Select one small behavior through a public subsystem boundary. Write a Google Test with an independently derived expected result.
2. RED: build and run the test; confirm that it fails for the intended missing or incorrect behavior, not because of broken setup.
3. GREEN: implement only what is needed to satisfy that behavior. Run the test again.
4. REFACTOR: if useful, improve the changed code without changing behavior; rerun affected tests. Continue with the next behavior rather than specifying every test upfront.

Prefer real collaborators and stable public interfaces. Do not test private implementation details, duplicate the production algorithm in assertions, or introduce abstractions solely for mocking. Inject deterministic inputs such as time when necessary. Never change expected results merely to obtain a passing test.

## Fragmentoy tests

- CPU: project validation, serialization and round trips, shader source/log handling, channel resolution, and frame/input state. Use explicit inputs, temporary files, and generated fixtures.
- GPU: use a real OpenGL context in a Google Test fixture, isolated/reset state, small render targets, and pixel readback. Cover pass order, self-feedback, cross-buffer feedback, uniforms, texture sampling, and failed shader recompilation preserving the previous working program, as applicable to the task. Derive expected pixels independently; use justified tolerances for floating-point output.
- Do not mock GL to establish rendering correctness. An unavailable context is a skipped or blocked GPU test, not a successful rendering test. Do not depend on unlicensed bundled assets or wall-clock timing.

TDD is not mandatory for exploratory diagnostics, visual UI layout, or build-only changes without a meaningful behavioral test. Verify those changes with appropriate build, smoke, or manual checks instead.

Run relevant CTest targets using the repository's documented configuration. Report the actual results, including failures, skips, and untested platforms. QA independently checks acceptance criteria; it does not rewrite production code without Lead's assignment.

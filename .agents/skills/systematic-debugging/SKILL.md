---
name: systematic-debugging
description: Diagnose bugs, build failures, failing tests, rendering artifacts, shader errors, crashes, and performance regressions before changing implementation code.
---
# Systematic debugging

Follow AGENTS.md and ARCHITECTURE.md. Establish the cause before making a production-code fix. Temporary diagnostic probes are allowed.

## 1. Investigate

- Record expected versus observed behavior; reproduce with the smallest input and exact build/run steps. If intermittent, capture the triggering conditions and frequency.
- Read complete relevant diagnostics. Inspect recent changes, configuration, and dependency versions; preserve unrelated work.
- Trace the first incorrect value or state across subsystem boundaries. Compare with a working case or the relevant specification. Do not assume a driver bug.

For graphics issues, inspect only the relevant parts of this checklist:
- Current GL context/thread, GL debug messages, shader compile/link logs and source mapping.
- FBO completeness, draw buffers, viewport, VAO, program, texture units, sampler types and filtering, texture formats, pixel-store state, and leaked GL state.
- Pass execution order, ping-pong ownership, read/write aliasing, frame uniforms, coordinate conventions, and texture orientation.
- Isolate a pass with a tiny deterministic shader and pixel readback. Use RenderDoc if available; use a native debugger or sanitizers for CPU faults. Measure performance before optimizing; account for GPU asynchrony.

## 2. Test a hypothesis

State a specific suspected cause, supporting evidence, and a prediction that could disprove it. Change one relevant variable at a time. Remove unsuccessful experimental changes without reverting other agents' edits. If evidence contradicts the hypothesis, return to investigation.

## 3. Fix and verify

Capture a regression test using the tdd skill when practical. Otherwise record a repeatable manual reproduction. Make the smallest durable fix at the source of the defect; avoid unrelated refactoring. Re-run the reproduction and relevant tests against the final changes. Remove temporary instrumentation. Report commands, results, and any unverified cases.

After three unsuccessful fix attempts, stop patching and escalate to Lead with evidence, rejected hypotheses, and architectural concerns. Escalate sooner if requirements conflict or the fix crosses ownership boundaries. Do not weaken tests, suppress errors, or silently substitute a workaround for a fix.

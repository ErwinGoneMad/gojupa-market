# Slice 1 checks

Run from the market repository root. Requirements: CMake 3.25 or newer, Make, and a C++23-capable compiler and standard library. T3 can expose the same commands as manual project actions from `t3.json`; nothing runs automatically.

| Command | What it proves |
| --- | --- |
| `cmake --workflow --preset smoke` | Configures, builds, and checks the test-only diagnostic printer. This is a tooling check, not a market test. |
| `cmake --workflow --preset acceptance` | Builds and runs only CTest entries labeled `acceptance`. **Intentionally fails until real acceptance tests are registered.** Missing tests are not a behavioral red result. |
| `cmake --workflow --preset sanitize` | Runs registered tests in a separate ASan/UBSan build. Initially this only exercises the smoke test. Use a compiler with the sanitizer runtimes available. |

## Clang and Cursor

Run in the worktree you want to review. On macOS, install LLVM once with `brew install llvm`. Use Node.js for the Cursor launcher and Python 3 for batch analysis.

```sh
bash tools/clang cursor
```

This configures the C++23 dev preset, checks the LLVM tools, installs the LLVM clangd extension if missing and opens Cursor. The generated workspace lives in `build/gojupa.code-workspace` and keeps its settings local. It disables duplicate C/C++ IntelliSense and leaves formatting manual. Use **Open in Cursor** under the T3 Clang actions to repeat this after a workflow.

- **Navigate.** Start in `tests/unit/foundation.cpp` when available. Follow `newOrder` with Cmd-click or F12, find references with Shift-F12 and return with Ctrl-minus. Earlier checkouts open `tests/tooling_smoke.cpp` instead. Follow `write_scenario_trace` to test navigation.
- **Refresh.** Run `bash tools/clang setup` after switching worktrees or changing targets. The dev preset exports `build/dev/compile_commands.json`. [The clangd config](../../.clangd) selects it directly. No symlink is required.
- **Analyze.** `bash tools/clang tidy` runs [selected checks](../../.clang-tidy) on project translation units from that database. It processes headers through their consumers and skips dependency targets. Warnings are advisory. Resolve build errors first.
- **Review style.** `bash tools/clang format-check` checks tracked and new C++ files under `src/` and `tests/` against [the formatter rules](../../.clang-format). It reports differences without rewriting files. Keep frozen tests unchanged. Review unrelated style differences separately.

These checks are manual and independent of behavior and sanitizer results. The [launcher](../../tools/clang) uses the existing CMake compiler selection. The generated workspace points at Homebrew LLVM when installed. If Cursor's shell command is unavailable, install it from the command palette.

## Approved test harness

D102–D104 · Session 12 approved GoogleTest for assertions and fixtures, with CTest as the runner. Integration belongs to the first authorized T3 test task. The current tooling smoke executable is independent of GoogleTest.

- Limit GoogleTest to test-enabled builds. Use a pinned immutable revision via CMake `FetchContent` and support a local dependency source. Record the chosen pin and acquisition path during setup. Keep production targets free of test dependencies.
- Put the two [approved scenarios](slice-one-fixture.md) in `tests/acceptance/`. Use `tests/support/` for shared fixture and diagnostic helpers and `tests/unit/` for separately approved component checks. Create directories only when needed.
- Ensure CTest reports the two scenarios separately under the acceptance label. Do not count the tooling check or a component check as acceptance coverage.

## When the acceptance tests are authorized

- Tag executable checks for the two [frozen behaviors](first-slice-acceptance.md) with the CTest label `acceptance`. Keep the tooling smoke test out of that label.
- Assert typed outcomes and canonical book state. On failure, call `write_scenario_trace` with preformatted strings for the command, before/after book, ordered fills, private reports, and public events. The helper is diagnostic only, never the oracle. The caller owns the strings for the duration of the call; format and print only when useful.
- Watch a compiled acceptance test fail for the intended behavioral assertion. Fix the implementation, then run that test unchanged. No-test, compile, and unrelated setup failures do not count as behavioral red.
- Sanitizers complement assertions. Default UBSan does not make defined unsigned wraparound an error. Check domain arithmetic explicitly.

## Staged TDD


| Stage | Required evidence before moving on |
| --- | --- |
| Author tests | Astra maps each approved assertion to A or B. Review the tests and fixture, then freeze the reviewed revision. No engine implementation in this task. |
| Establish the foundation | Separately authorize the minimum compilable interfaces and real startup, registration, resting submission, routing, snapshot and recorder behavior needed for setup. Test that foundation independently. Do not add fabricated responses, test-only book injection or deliberate defects. |
| Establish red | Show that setup succeeds in each compiled case. Record the exact command, revision, scenario and intended failing assertion for each. If a case already passes, report the gap and investigate it with the owner. Never break working behavior to manufacture evidence. |
| Implement | After review of the red evidence, Neon implements missing behavior against the same tests. Escalate any proposed contract or frozen assertion change separately. |
| Verify | Compare with the frozen test revision. Run the unchanged acceptance cases, approved component tests, smoke and ASan/UBSan checks. Record actual outcomes and any gaps. |
| Review | Obtain independent review against the contracts and diff. Resolve invariant issues, remove scope drift, reconcile documentation and submit for human review and merge. |

Benchmarks follow correctness. No performance threshold is part of this acceptance gate.

# Slice 1 checks

Run from the market repository root. Use CMake 3.25 or newer, Make and a C++23-capable compiler and standard library. T3 can expose the same commands as manual project actions from `t3.json`.

## Reproduce the foundation checks

Record the starting revision and compare the frozen files against it before and after the task. For a branch review, set BASE to the approved starting commit. Use the offline setup below if needed.

```sh
git status -sb
git rev-parse HEAD
git diff --exit-code "${BASE:-HEAD}" -- tests/acceptance tests/support/slice_one_fixture.hpp
cmake --workflow --preset smoke
cmake --preset dev
cmake --build --preset dev
ctest --test-dir build/dev -N -L '^acceptance$'
ctest --test-dir build/dev -L '^foundation$' --no-tests=error --output-on-failure
ctest --preset acceptance
ctest --test-dir build/dev --no-tests=error --output-on-failure
cmake --workflow --preset sanitize
```

Run the acceptance and sanitizer commands independently so a failing acceptance run cannot skip the sanitizer build.

| Check | Interpretation |
| --- | --- |
| Smoke | The scenario printer works. It exercises no market behavior. |
| Foundation | The public API registers the instrument and rests the seed. A snapshot taken before submission remains empty. |
| Acceptance | Expect exactly two cases. At S1-02 both fail after setup at the buyer event assertions in [both cases](../../tests/acceptance/slice_one.cpp). An empty suite, a compilation error or a failed seed cannot establish red. At S1-03 both pass unchanged. The full dev run must also include tooling and foundation. |
| Sanitize | Runs registered tests with ASan and UBSan. A failed assertion also produces a nonzero exit. Inspect sanitizer diagnostics separately. |

The [Linux review](../slice-one-status.md) used `ASAN_OPTIONS=detect_leaks=0 cmake --workflow --preset sanitize` after LeakSanitizer reported that process tracing prevented startup. Leave leak detection enabled on hosts that support it. Record the exception whenever used.

S1-01 pins GoogleTest v1.18.0 at `063de7e9578f82b369302001269680b4b1553359` through test-only CMake FetchContent. For offline use, configure each preset with a verified local copy before building. Substitute the absolute source directory containing GoogleTest's top-level CMakeLists.txt.

```sh
cmake --preset dev -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/path/to/googletest
cmake --preset sanitize -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/path/to/googletest
```

## Clang and Cursor

Use the same worktree in T3 and Cursor. On macOS, install LLVM once with `brew install llvm`. Use Node.js for the Cursor launcher and Python 3 for batch analysis.

```sh
bash tools/clang cursor
```

This configures the C++23 dev preset, checks the LLVM tools, installs the LLVM clangd extension if missing and opens Cursor. The generated workspace lives in `build/gojupa.code-workspace` and keeps its settings local. It disables duplicate C/C++ IntelliSense and leaves formatting manual. Use **Clang: open in Cursor** in T3 Actions to repeat this after a workflow.

- **Navigate.** Start in `tests/acceptance/slice_one.cpp` for matching or `tests/unit/foundation.cpp` for seeding. Follow `submitBuy` into the fixture. Follow `newOrder` with Cmd-click or F12, find references with Shift-F12 and return with Ctrl-minus. Earlier checkouts open `tests/tooling_smoke.cpp` instead. Follow `write_scenario_trace` to test navigation.
- **Refresh.** Run `bash tools/clang setup` after switching worktrees or changing targets. The dev preset exports `build/dev/compile_commands.json`. [The clangd config](../../.clangd) selects it directly. No symlink is required.
- **Analyze.** `bash tools/clang tidy` runs [selected checks](../../.clang-tidy) on project translation units from that database. It processes headers through their consumers and skips dependency targets. Warnings are advisory. Resolve build errors first.
- **Review style.** `bash tools/clang format-check` checks tracked and new C++ files under `src/` and `tests/` against [the formatter rules](../../.clang-format). It reports differences without rewriting files. Keep frozen tests unchanged. Review unrelated style differences separately.

Compare warnings and paths with the reviewed baseline at `4d5be70`. Report new diagnostics separately. The [launcher](../../tools/clang) uses the existing CMake compiler selection. The generated workspace points at Homebrew LLVM when installed. If Cursor's shell command is unavailable, install it from the command palette.

## Approved test harness

D102–D104 · GoogleTest supplies assertions and fixtures. CTest runs them. Keep production targets free of test dependencies. Use `tests/acceptance/` for the two approved cases, `tests/support/` for shared helpers and `tests/unit/` for separately approved component checks.

- Reserve the CTest label `acceptance` for the two [frozen behaviors](first-slice-acceptance.md). Use `tooling` and `foundation` for the other checks.
- Assert typed outcomes and canonical book state. On failure, call `write_scenario_trace` with preformatted strings for the command, before/after book, ordered fills, private reports, and public events. The helper is diagnostic only, never the oracle. The caller owns the strings for the duration of the call; format and print only when useful.
- Watch a compiled acceptance test fail for the intended behavioral assertion. Fix the implementation, then run that test unchanged. No-test, compile, and unrelated setup failures do not count as behavioral red.
- Sanitizers complement assertions. Default UBSan does not make defined unsigned wraparound an error. Check domain arithmetic explicitly.

## Staged TDD

D109–D111

| Stage | Required evidence before moving on |
| --- | --- |
| Author tests | Astra maps each approved assertion to A or B. Review the tests and fixture, then freeze the reviewed revision. No engine implementation in this task. |
| Establish the foundation | Separately authorize the minimum compilable interfaces and real startup, registration, resting submission, routing, snapshot and recorder behavior needed for setup. Test that foundation independently. Do not add fabricated responses, test-only book injection or deliberate defects. |
| Establish red | Show that setup succeeds in each compiled case. Record the exact command, revision, scenario and intended failing assertion for each. If a case already passes, report the gap and investigate it with the owner. Never break working behavior to manufacture evidence. |
| Implement | After review of the red evidence, Neon implements missing behavior against the same tests. Escalate any proposed contract or frozen assertion change separately. |
| Verify | Compare with the frozen test revision. Run the unchanged acceptance cases, approved component tests, smoke and ASan/UBSan checks. Record actual outcomes and any gaps. |
| Review | Obtain independent review against the contracts and diff. Resolve invariant issues, remove scope drift, reconcile documentation and submit for human review and merge. |

Benchmarks follow correctness. No performance threshold is part of this acceptance gate.

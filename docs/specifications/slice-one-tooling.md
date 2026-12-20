# Slice 1 checks

Run from the market repository root. Requirements: CMake 3.25 or newer, Make, and a C++23-capable compiler and standard library. T3 can expose the same commands as manual project actions from `t3.json`; nothing runs automatically.

| Command | What it proves |
| --- | --- |
| `cmake --workflow --preset smoke` | Configures, builds, and checks the test-only diagnostic printer. This is a tooling check, not a market test. |
| `cmake --workflow --preset acceptance` | Builds and runs only CTest entries labeled `acceptance`. **Intentionally fails until real acceptance tests are registered.** Missing tests are not a behavioral red result. |
| `cmake --workflow --preset sanitize` | Runs registered tests in a separate ASan/UBSan build. Initially this only exercises the smoke test. Use a compiler with the sanitizer runtimes available. |

## When the acceptance tests are authorized

- Tag executable checks for the two [frozen behaviors](first-slice-acceptance.md) with the CTest label `acceptance`. Keep the tooling smoke test out of that label.
- Assert typed outcomes and canonical book state. On failure, call `write_scenario_trace` with preformatted strings for the command, before/after book, ordered fills, private reports, and public events. The helper is diagnostic only, never the oracle. The caller owns the strings for the duration of the call; format and print only when useful.
- Watch a compiled acceptance test fail for the intended behavioral assertion. Fix the implementation, then run that test unchanged. No-test, compile, and unrelated setup failures do not count as behavioral red.
- Sanitizers complement assertions. Default UBSan does not make defined unsigned wraparound an error. Check domain arithmetic explicitly.

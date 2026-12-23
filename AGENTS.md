# Contributing to librtp

## Scope

One packet per call, no allocation, no global state. Anything that needs state across packets, and
anything SDP decides, such as which extension ID means what, belongs to the caller.

## Tests

- `tests/test_rtp.c` tests each function. `tests/e2e/` checks librtp against FFmpeg and Wireshark,
  which share no code with it. Prefer an end-to-end test when either can judge the behavior.
- Take expected values from outside librtp: literal bytes, RFC test vectors, or another
  implementation.
- Test every changed behavior, including each new status a function can return. On error, nothing is
  written: fill outputs with a sentinel and compare them afterwards.
- Break the code on purpose to see a new test fail before you trust it passing.

## Checks

| Change | Run |
| --- | --- |
| Anything | `make check` |
| Parsing or size arithmetic | Also `make test-sanitizers` and `make fuzz` |

On macOS, `brew install llvm` provides clang-tidy and libFuzzer. GCC on Linux catches warnings that
Clang does not, such as `-Wtype-limits`.

## Changes

Use Conventional Commits (`fix: …`) on a branch. Note user-visible changes in `CHANGELOG.md`. The
version lives in `include/rtp/rtp.h`.

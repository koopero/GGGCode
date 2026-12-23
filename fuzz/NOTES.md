# Where the safety work stands

Notes for whoever picks up this work next. Last updated 2026-12-23.

The goal: a host stays in control of the language. Memory and work are limited,
and no input may put a machine into a state that `reset()` can't undo. Both
engines should also answer every program with the same values.

What has been fixed is in the [changelog](../CHANGELOG.md), under Unreleased. How
to run the fuzzers is in the [README](README.md).

## State

- Memory limits, the work limit and `reset()` are in both engines, and every
  fuzzed program is also run under small limits and compared with a new machine
  after a reset.
- The last run found nothing: `npm run fuzz` with seed 170001 (90 seconds, 4 jobs)
  and `npm run fuzz:laws` with seed 570 (90 seconds, 2 lanes). The runs before it
  each found one to five small differences, nearly all in malformed values, so a
  longer run will probably find more.
- No crash or real hang turned up in these last rounds.

## Left as it is

- **`O$i` on a line that writes to `i`** (`request-id-reads-target`). TypeScript
  works out the request id before the command starts, C++ as it reads the line.
- **Two buffers or procedures with one name**, after a rename. Both engines agree,
  and only the first can be reached by name.
- **The fixed build has no NaN**: 0/0 is ∞ there. Modulo by 0 also differs, and
  the functions it doesn't support fail with `F7`.

## Open

- **The fixed build picks other cells for some `G40` maps** with a nearest filter:
  `G40 R2 W"bd" T1 M$1*F1` after the usual prologue. Double and float agree with each
  other. With `F0` (linear) all three agree, but for precision. Not looked into yet.

## What the fuzzers don't look at

Skipped on purpose, so a bug here would go unseen:

- `Q30` and `rand` (random numbers), `D` commands (each engine's own metadata) and
  `G13` (a display only TypeScript has).
- Runs that end in `F2` or `F9`. TypeScript drops the host's later lines there, and
  C++, which reads a stream, goes on with them.
- Output past 8 MB, where the harness cuts it.
- Lines that don't start with a command, unless `--junk` is given.
- In the `precision` law, `M` with a `/`. Q16.16 can't hold 1/3, so a position that
  should be a whole cell can come out further below it than sampling forgives
  (`coordinateEpsilon`), and the fixed build takes the cell before.
- Also in the `precision` law, ranges cut in parts (`0:1/4`) or with a fractional
  step (`0:9:.2`), and numbers with a negative exponent. Q16.16 can't hold them
  exactly, and the error shows as a truncated integer, a drift or a 0.

The C++ harness is built with `-ffp-contract=off`. Without it clang fuses
multiply and add, and `G40` can pick another cell than JavaScript does. A device
build may still do so.

## Traps

- **A `hang` may only be slow.** Under the sanitizers a program inside its limits can
  take over 4 seconds, more on a busy machine. Pass `--timeout 15000`, and replay
  the original program before believing one: shrinking uses a short timeout and
  can lose the cause.
- **After a limit, host lines are dropped** in TypeScript, but only for
  `LimitExceeded`. Tests in `ts-test/MachineRuns.test.ts` hold it to that.
- **`avoid` patterns hide new bugs too.** `.` doesn't match a `\r`, so use `[^\n]*`.
- **After editing `cases/`**, run `npm run build`: it regenerates the golden file, the
  C++ cases and the docs.

## Next

1. Fuzz for longer, with new seeds and a higher `--hostile`.
2. Turn two throwaway checks into scripts here. One ran every operator on awkward
   values (0, negatives, ∞, ∅) and compared the engines. The other sent 22 hostile
   programs to each of the TypeScript, double and fixed engines. Both passed, but
   neither is in the repository.

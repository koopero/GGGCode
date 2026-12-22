# Where the safety work stands

Notes for whoever picks up the `safety` branch next. Last updated 2026-12-22.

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

## To decide

- **`P10 E`** (`print-encoding` in known.yaml). TypeScript takes it as an output
  encoding, but it is undocumented and half works: `E"0H"` is ignored and `E5`
  prints `V0J0f`. C++ prints it as values. Either drop it from TypeScript
  (suggested) or add it to C++.

## Left as it is

- **`O$i` on a line that writes to `i`** (`request-id-reads-target`). TypeScript
  works out the request id before the command starts, C++ as it reads the line.
- **Two buffers or procedures with one name**, after a rename. Both engines agree,
  and only the first can be reached by name.
- **The fixed build has no NaN**: 0/0 is ∞ there. Modulo by 0 also differs, and
  the functions it doesn't support fail with `F7`.

## What the fuzzers don't look at

Skipped on purpose, so a bug here would go unseen:

- `Q30` and `rand` (random numbers), `D` commands (each engine's own metadata) and
  `G13` (a display only TypeScript has).
- Runs that end in `F2` or `F9`. TypeScript drops the host's later lines there, and
  C++, which reads a stream, goes on with them.
- Output past 8 MB, where the harness cuts it.
- Lines that don't start with a command, unless `--junk` is given.
- In the `precision` law, `M` with a `/`. Those positions fall on the edge between
  two cells, where a float rounds to the other side.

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

1. Settle `P10 E`, then delete its entry from known.yaml.
2. Fuzz for longer, with new seeds and a higher `--hostile`.
3. Turn two throwaway checks into scripts here. One ran every operator on awkward
   values (0, negatives, ∞, ∅) and compared the engines. The other sent 22 hostile
   programs to each of the TypeScript, double and fixed engines. Both passed, but
   neither is in the repository.

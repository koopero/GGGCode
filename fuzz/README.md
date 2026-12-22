# Fuzzer

Generates GGGCode programs, runs each on the TypeScript and C++ engines, and
reports anything the docs promise can't happen:

| kind | meaning |
| --- | --- |
| `crash` | an engine's process died |
| `hang` | no reply before the timeout |
| `ub` | undefined behaviour in C++, from UBSan |
| `throw` | a TypeScript hook threw (`F11`) |
| `self` | feeding the program line by line gave another answer, or it changed JavaScript's `Object.prototype` |
| `diverge` | the engines answered with different values |

It needs `clang++` or another compiler with ASan and UBSan. The C++ side is
built to `dist/fuzz/` when a header changes.

```bash
npm run fuzz -- --seconds 40 --jobs 4      # search, 4 processes side by side
npm run fuzz -- --seed 7 --runs 500        # the same programs every time
npm run fuzz:known                         # replay the bugs in known.yaml
printf 'P10 V1:3\n---\nG30 S2\n' | npx tsx fuzz/probe.script.ts   # try programs by hand
```

Findings are shrunk to a few lines, printed, and written to
`dist/fuzz/findings.json` (`findings-<seed>.json` without `--jobs`). The exit
code is 1 when there are any.

| option | default | |
| --- | --- | --- |
| `--seed`, `--runs`, `--seconds` | random, 5000, none | `--seconds` replaces `--runs` |
| `--jobs` | 1 | processes, on seeds `seed`, `seed+1`, … |
| `--only` | all | comma list of kinds |
| `--engines` | `double,float,fixed` | C++ builds; only `double` is compared with TypeScript |
| `--hostile` | 0.03 | how often an odd value or name is used |
| `--timeout` | 4000 | ms before a program counts as hung |
| `--all` | off | also report differences that `known.yaml` explains |
| `--junk` | off | compare every program, malformed lines and stopped runs too |

## Limits and reset

Every program also runs with small memory and work limits, in both engines. It
must stay within its memory, and after a `reset()`, whether at the end, from
inside the output or from the middle of a command, the machine must answer a fixed set of commands
exactly as a new one does. In C++ the check uses the bytes really allocated.

## Known bugs

[known.yaml](known.yaml) lists what has been found and not fixed, each with a
minimal program and its cause. Its `avoid` patterns stop a known difference from
burying new ones, but they also hide new differences on the same lines, so
delete an entry as soon as its bug is fixed. `npm run fuzz:known` fails when an
entry no longer shows its bug.

`avoid` covers only `diverge`. Known crashes, hangs and UB still show up in a
search until they are fixed.

One bug is not in the list because both engines agree on it, so a replay can't
tell it from correct behaviour: renaming a buffer or procedure to a name already
in use leaves two with that name, and only the first can be reached by it.

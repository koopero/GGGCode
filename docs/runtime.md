# GGGCode Runtime

How a GGGCode program actually executes — the machine, the parse pipeline, the command-hook
lifecycle, value expansion, and matrix registers. For the language itself see the
[tour](tour.md); for individual commands see the [command reference](commands.md); for
vocabulary see the [glossary](glossary.md). File references point at the TypeScript
reference implementation in the
[repository](https://github.com/koopero/GGGCode/tree/main/ts).

## The machine

`Machine` ([Machine.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/Machine.ts))
is the execution engine. It holds:

- a **queue** of work items (`queue`, `queuePointer`) — parsed lines plus callback items;
- a **stack** of control frames (`stack`) — used by flow control to capture/skip blocks;
- shared **state** (`state`) and per-command state (`commandState`);
- a **register** store, reached via `getRegisterList(class)` (see [Registers](#matrix-registers));
- output, emitted as an `"output"` event and via `output()` / `outputOk()` / `outputFail()`.

`run(code)` parses the source into line tokens, pushes them onto the queue, and ticks
through it. Because items execute from a queue with a moving pointer, a command can splice
*new* lines in to run next — `enqueueLines()` (procedure bodies), `enqueueLoop()`
(iteration) and `restartBlock()` (jumps) do exactly this, which is how flow control
composes without the core language having loops. Growth is bounded by `limits.maxQueue`.

Each command returns a control line. By default that is `OK`; a request id set with
`O<id>` on the line is captured (`requestId`) and echoed back; a failure is emitted by
`outputFail(code)` as an `F<code>` argument (codes in `GGGFail`, listed in
[commands.md](commands.md#responses--failures)).

## Parse pipeline

Parsing is layered, each layer in its own file:

```
ParseLines  -> split source into lines               (ParseLines.ts)
  ParseLine -> command + comment + argument tokens    (ParseLine.ts)
    ParseArg  -> one code-letter argument             (ParseArg.ts)
      ParseData -> the value language inside an arg    (ParseData.ts)
```

`ParseData` is where the richness lives: it tokenizes numbers, hex/normalized encodings,
unitary constants, strings, ranges (`:`, `>`, `/`, `*`), multi-axis (`|`), lists (`,`), and
references (`$name`, subscripts, `@` offsets) into a flat `Primitive[]`.

`StreamParser`
([StreamParser.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/StreamParser.ts)),
a character-by-character front end, is deprecated. Nothing uses it and it no longer compiles.

## Value expansion: `Solve`

Parsing produces `Primitive`s — including unexpanded ranges and references — not final
numbers. `Solve`
([Solve.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/Solve.ts))
is a **generator** that lazily expands a
primitive into the concrete stream a command consumes. Nothing is materialized until a hook
pulls it:

- a `RangeAxis` (`1:5`, `0:10/5`) expands to a stream of scalars;
- a `RangeAxes` (multi-axis, `a|b`) expands coordinate-wise;
- a `Reference` reads values (or, with `@`, flat offsets) from a register.

Any component of a range or axis may itself be a `Reference` (`0:$n`, `$m[0|$y]`,
`$r[$i[0]]`). `Solve` reads it first and expands the axis once per value it yields, so
a multi-valued reference gives one range or coordinate per value.

Because `Solve` is lazy, a sweep like `$frame[0:640|0:480]` never builds an intermediate
array — values flow one at a time into the command's `Value` hook.

## Command-hook lifecycle

A command is an object of hooks
([Language.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/Language.ts),
`Command`). As
`execLine` walks a formalized line it calls them in order:

```
hookStack    (control frames only: Run / Capture / Skip / Error — decides the line's fate)
hookCommand  once, before arguments
  hookCode     once per argument, when its code letter is known
    hookValue    once per solved value under that argument
  hookEndArg   once per argument, after its values
hookEnd       once, after all arguments
```

`hookStack` is what flow control uses: a `T10`/`T9` frame returns `Capture` to swallow
following lines into a block body, `Skip` to drop them, or `Run` to let them dispatch
normally. A `T21` jump's seek frame uses `Skip` to pass over lines on the way to its label
(see
[gggtxCommands.ts](https://github.com/koopero/GGGCode/blob/main/ts/gggtx/gggtxCommands.ts)).
The other hooks let a
command stream-process values without buffering — e.g. `P10` formats each value as it
arrives, and the matrix write commits values into a buffer one at a time. A hook receives
`{ machine, command, state, code, value, frame }`.

## Matrix registers

Buffers are `Matrix` instances
([Matrix.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/Matrix.ts)): a typed,
multi-dimensional array with `dim` (dimensions, component-first — `dim[0]` is the
innermost/stride-1 axis) and flat `data`. Coordinates map to flat offsets via the `Dim*`
helpers ([Dim.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/Dim.ts));
out-of-bounds reads degrade rather than throw.

Commands select registers by index (`R0`) or name (`R"img"`). `L"img"` only
assigns or changes a name on commands that create or edit a register; `$img`
reads its values inside an argument. All three forms resolve through a shared
`NamedList`
([NamedList.ts](https://github.com/koopero/GGGCode/blob/main/ts/ggg/NamedList.ts)).
`getRegisterList(class)`
returns the list for a register class — buffers are keyed by `Matrix`, procedure bodies by
their own marker, so different subsystems share the addressing without colliding. `G10`
reads a buffer back as a replayable `G20` write, which makes matrices round-trippable as
source text.

### Text buffers

`G30 T"Text"` makes a buffer whose cells hold text, one text of any length to a cell. `S`
counts texts, not characters. `G20`, `G10`, `G25` and `G1` work as they do for numbers:

```text
G30 L"names" T"Text" V"Lamp","Kitchen fan"
G20 R"names" P1 V"Fan"
G10 R"names"                  ; answers G20 R0 P0 V"Lamp","Fan"
```

- **A reference hands its text to the command, like a quoted string.** `L$names[0]`,
  `T11 R$names[1]` and `G20 R$names[0] V5` all work. Where only a number will do, as in a
  range, a coordinate or a subscript, a text cell yields nothing.
- **`T"Text(16)"` sets a longest length**, in bytes of UTF-8. It is a ceiling, and reserves
  no memory. A longer text fails with `OK F9; text too long` and the cell keeps what it had;
  text is never cut short. A later `G30` can raise the limit, or remove it with `T"Text"`.
  Lowering it fails while a text is too long for it.
- **Text and numbers don't mix.** A number written to a text buffer fails with
  `OK F9; not text`. A buffer of numbers passes over text, and the values after it move up.
  A buffer can't change from one kind to the other.
- **`G30` checks every value before it changes anything.** `G20` writes values as they
  arrive, so those before a bad one stay.
- **In a condition, text is true unless it is empty.** `T9 A$names[0]` runs its block if
  the cell has any text, even `"0"`.
- **`A` commands work on text:** they [join, split, pad, compare and read it](gggax.md).
- **`G` commands can set and copy text, and nothing else.** `Q` operators other than `set` fail,
  and so do `G40`, `G41` and `G42`, a command that would write numbers into a text
  buffer, and a `T9` whose `R` names one.
- **`P13` prints text and numbers together**, as a comment: `P13 A$names[0],": ",$on[0]`
  answers `;Lamp: 1`. Two numbers in a row have a comma between them.
- **A [stream](gggsx.md#streams-of-text) can hold text too**, opened with `S30 T"Text"`.
- **A C++ build can leave out text buffers, streams and commands** with
  [`GGGAX_ENABLE=0`](cxx.md#runtime-composition). `T"Text"` then fails with
  `OK F9; unknown storage`, and `D5` doesn't list `Text`.
- `G10` and `G25` always quote text, whatever `E` asks for, and start a new line after about
  4096 bytes of it. A text too long to quote within a machine's `maxLineLength` can be stored
  but not sent back to it.

In a host, `new Matrix( { dim: [4], storage: "Text" } )` makes one, and `readText()` and
`writeText()` reach its cells. The number methods do nothing to it.
[C++ hosts](cxx.md#text-matrices) use `TextMatrixT`.

## Blocks, labels and jumps

Every body the machine queues runs as a **block**: a procedure run (`T11`), the half of a
conditional that ran (`T9`), one pass of an iteration (`T9 V`), one async fire (`T12`).
Each queued line carries its block, and the block keeps its lines. Lines the host feeds
belong to no block. The C++ engine never stores them, and a stream has no end to search
to, which is why labels and jumps exist only inside blocks.

```ggg
T10 L"p"
  P10 V1
  T21 R"end"      ; jump ahead
  P10 V2          ; passed over
  T20 L"end"
  P10 V3
T0
T11 R"p"          ; -> 1, 3
```

`T21 R"x"` does the same thing whichever way the label lies:

1. It drops whatever is left of its block and queues the block's lines again from the
   start (`restartBlock`).
2. It pushes a **seek frame**. The seek frame's `hookStack` returns `Skip` for every line
   except a `T20` at the block's own depth. It counts `T9`/`T10` openers against `T0`,
   so a label inside a nested block never matches.
3. Each `T20` the seek lets through compares its own name with the target and removes
   the frame on a match. The comparison runs in `T20`'s own hook because the gate sees
   only the command, not its arguments. Execution carries on from the line after the label.
4. A check queued after the replayed block catches a seek that never matched. It removes
   the frame and fails with `LabelNotFound` (`F10`).

Rules that follow from this:

- **First label wins.** Labels are found by reading the block's text from the top.
- **Each iteration pass is its own block.** A jump restarts only the pass it is in, and
  the pass keeps its value.
- **A block owns its lines.** A procedure redefined while it runs keeps jumping within
  the body it started with.
- **`T20` or `T21` outside a block fails** with `StackError` (`F4`).
- **Passed-over lines are free.** They don't count against the work budget, because
  every restart still needs a `T21` that does count. A jump loop therefore spends the
  budget at the same rate however far back its label is.

`A`/`Y`/`N` make a jump conditional, as on `T9`. A conditional jump back is a loop,
bounded like any other machine work by the [recursion guard](#the-recursion-guard).

## Async procedures: repetition lives in the host

Loops written in the language, whether `T9 V` iteration, a `T21` jump back or a procedure
that runs itself, are bounded: together they get at most `maxQueue` lines of work each
time the host drives the machine. GGG deliberately has no loop that runs past that. On
embedded hardware such a loop could monopolize the device until reset. Open-ended
repetition instead comes from exporting a procedure and letting the **host** run it.

```ggg
T10 L"blink"          ; define
  P10 V1
T0
T12 R"blink" S500 G10 ; every 500ms, 10 times
T12 R"blink" S500     ; every 500ms, forever
T12 R"blink" G0       ; cancel
```

`T12` does not run anything. It adds the procedure to the machine's schedule; the host
then calls:

```typescript
machine.poll( now )   // -> how many procedures fired
```

The host owns the clock and the cadence — `machine.poll( millis() )` from an Arduino
`loop()`, a `setInterval` in Node. Three rules matter:

- **Scheduling starts at the first poll.** At export time the machine has no clock, so a
  procedure's first deadline is set the first time the host supplies a `now`.
- **One fire per poll, per procedure — no catch-up.** If a poll arrives long after the
  interval elapsed, the procedure fires *once* and the next deadline is rebased on `now`.
  A host that polls every 10s with `S100` gets one fire per poll, not a hundred.
- **Bodies are bounded.** A fired body goes through the same queue as `T11`, capped by
  the work budget below, so runaway recursion fails with `QueueOverflow` rather than
  spinning.

### The recursion guard

A procedure may run itself (`T11` inside its own body, directly or through a cycle), and a
block may jump back to its own label, so both engines bound such work — and bound it
*identically*:

- **`maxQueue` (default 1024) is a budget of machine-enqueued work per host drive**, not a
  queue depth. Depth is useless here: both engines splice a body in at the *front* to keep
  nested calls ordered, so during recursion the queue stays about two items deep no matter
  how long it runs.
- **Only work the machine enqueued counts.** Lines the host feeds are exempt, so where the
  budget trips does not shift with the size of the program that triggered it. This is what
  makes the two engines agree: C++ feeds host input straight to `parse()` and never sees it
  in the queue either.
- On exhaustion the queued work is dropped and `QueueOverflow` (`F2`) is emitted. The
  machine stays responsive.
- A block the dropped work left open is closed, so it can't swallow the host's next lines.
- **The defaults are live.** The guards read `if ( limits.maxQueue && … )`, so an absent
  limit disables them — TS therefore ships real defaults matching the generated C++ ones
  rather than an empty object.

Given the same `maxQueue`, both engines produce byte-identical output for a self-running
procedure and for an endless jump loop, asserted in `ts-test/gggtxFlow.test.ts` and cxx
`test_flow_procedures` / `test_flow_jumps`.

This is what makes the language Turing complete — an unbounded export that reads and
writes registers and conditionally re-exports itself is a Turing machine — while keeping
the halting decision outside the language. A runaway program consumes host ticks, and the
host can simply stop granting them.

Because time is a parameter rather than something the machine reads, async behaviour is
deterministic and conformance-testable: a case declares `polls: [ 0, 200, 500 ]` and both
engines replay the same clock.

The `ggg` CLI is one such host and polls for you (`--tick <ms>`, default 10), so exported
procedures just run:

```bash
ggg -a blink.ggg      # T12 R"blink" S200 G5 -> five runs over ~1s, then exits
```

Its ticker also decides when the process ends: polling continues while anything is
scheduled and stops once input has ended and the schedule is empty. A script with a
bounded export finishes its runs and exits; an unbounded one keeps going until you stop
it, which is the host-owns-halting property made concrete.

## The work limit

`maxWork` bounds how long a program can keep the machine busy. It covers one line of the
host's with everything that line sets running, or one `poll()`. The default is 8388608 in
TypeScript and 4194304 in C++; 0 turns it off.

A unit is about one value: read, written, sampled or stepped over. A `G41` costs a unit per
kernel cell for every cell it writes, and text costs a unit per 8 characters. `A41`, `A45` and `A46` pay for the text they
search and compare. Going over
stops the line, drops what it queued, and fails with `OK F9; too much work`. The next line
starts with a full allowance. A buffer command that is stopped has already written some of
its cells.

Units aren't seconds. On a desktop, the slowest programs we tried stop within about 10
seconds in TypeScript and 2 in C++; a microcontroller takes far longer, so set a lower limit
there. For a limit in time, override `shouldStop()` (or pass it to the TypeScript
constructor). The machine asks about every 1024 units, and stops the line when it returns
true:

```typescript
let deadline = 0
const machine = new KitchenSinkMachine( { shouldStop: () => Date.now() > deadline } )
deadline = Date.now() + 100
await machine.run( program )
```

In TypeScript this is the only way for a host to interrupt a program, since no timer or event
fires while one runs. `shouldStop()` can also call `machine.reset()`.

A custom command that loops should call `machine.work( units )` as it goes, and return when
that is false. The machine then reports why.

## Memory limits and reset

A host decides how much memory a program may hold. No command reads or changes these
limits. Each is in bytes, and 0 turns it off:

| Limit | Covers | TypeScript | C++ |
| --- | --- | --- | --- |
| `maxMemory` | everything below, plus the running line and queued work | 256 MB | 16 MB |
| `maxMatrixMemory` | buffers a program makes or resizes, and `G25` watches | 192 MB | 12 MB |
| `maxProcedureMemory` | procedure and block bodies, stored or running | 16 MB | 1 MB |
| `maxStreamMemory` | [streams](gggsx.md) a program opens | 16 MB | 1 MB |

- **Memory is checked before it is allocated**, because a small target without exceptions
  can't recover from a string or vector that fails to grow. A command that would go over
  fails with `OK F9; out of memory`, and the machine carries on.
- **A body that doesn't fit is refused whole.** The lines up to its `T0` are passed over,
  never run as commands.
- **The figures are close, not exact**: the sizes of what is stored, plus an allowance per
  object. Leave headroom; the fuzzer checks C++ stays under twice `maxMemory`. A device
  should set its own limits, below what it has free.
- **Text counts by its length**, in bytes of UTF-8, on top of a fixed amount for each cell.
  A cell given a shorter text gives the difference back.
- A host's own buffers don't count until a program resizes them, though text a program
  puts in one does. What a program prints
  doesn't count either: `run()` in TypeScript collects it for the caller.

`machine.reset()` puts a machine back as the host set it up. It drops the half-read line,
open blocks, queued and scheduled work, procedures, streams, and buffers programs made.
Commands and limits stay, and so do the stream sources and sinks the host offers, bound to
nothing. So do the host's own buffers, under their original names and shapes, with
whatever values the program left in them. After a reset, a host must look its buffers up
again rather than use a pointer to one a program made.

Only the host can call it, at any time, including from an output listener or `write()`.
While a line is running, it breaks into it at the next unit of work, even in the middle of a
long `G41`. Only a host's own command that never returns, and never calls `work()`, can hold
it up.

An extension with memory of its own reserves it from `machine.memory`, and frees it on the
`"reset"` event (TypeScript) or in `onReset()` (C++).

## Subsystems and the C++ port

The core (`ts/ggg/`) is data + dispatch only; behaviour is supplied as command sets loaded
by subsystem: `ggggx` (graphics/matrix), `gggpx` (print), `gggtx` (flow). A case declares
which it `needs`; `gggdx` adds machine-readable protocol self-description.
The conformance harness loads exactly that union
([conformance.ts](https://github.com/koopero/GGGCode/blob/main/ts/cxx/conformance.ts)).

The C++ port (`cxx/`) mirrors the TypeScript reference. Shared enums, operator tables, and
storage descriptors are **generated** from the TS source of truth (`buildCxxDefs`), and the
conformance corpus (`cases/*.yaml`) is compiled into a C++ test table (`buildConformance`).
The two engines agree on each case's decoded `values` within a global epsilon; byte-exact
output is asserted only where a case opts in. This is why behaviour documented in
[cases.md](cases.md) holds for both engines.

See the [protocol guide](protocol.md) for the interface between command metadata
and gggdx, and the [C++ guide](cxx.md) for a compiling runtime example and all
feature gates.

### C++ numeric backends

The C++ runtime defaults to `ggg::FloatTraits`: language and register values use
single-precision float, while normalized sampler/blitter coordinates use double.
`ggg::DoubleTraits` is available when language/register values also need double
precision.

Fixed-point is an explicit opt-in, either as a template argument or for the whole build:

```cpp
ggg::MachineT<ggg::FixedTraits> machine;
// or: -DGGG_DEFAULT_TRAITS=::ggg::FixedTraits
```

`ggg::FixedTraits` uses signed Q16.16 language/register values (`int32_t`, step
`1/65536`, range approximately `-32768..32768`) and a higher-precision fixed
sampler coordinate. Parsing, formatting, arithmetic, constants, range solving,
and matrix sampling stay in integer code. The fixed type deliberately has no
floating-point constructor or conversion, so an
accidental float seam fails to compile instead of quietly pulling floating-point helpers
into embedded firmware. Its `sin`, `cos`, `atan`, and `atan2` matrix operators use a
24-step integer CORDIC kernel with 30 fractional working bits. Fixed matrix operators not
yet connected to an integer kernel (the remaining trigonometric and hyperbolic functions,
logarithmic, exponential, and power operators) report the existing `BadOperator` failure.

Conformance cases that require IEEE range or semantics declare `requiresFloat: true` in
their `cases/*.yaml` record. Float and double backends still run those cases; the fixed
backend skips only that explicit set.

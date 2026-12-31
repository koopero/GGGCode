# Changelog

## Unreleased

### Added

- Text buffers, in both engines. `G30 T"Text"` makes a buffer that holds one
  text of any length in each cell, and `T"Text(16)"` one with a longest length
  in bytes of UTF-8. `G20`, `G10`, `G25` and `G1` work on them, and `$names[0]`
  hands a cell's text to a command like a quoted string, so a buffer can hold
  names of buffers and procedures. Operators, `G40`, `G41` and `G42` stay
  numeric. Text counts against `maxMatrixMemory` by its length. See
  [Text buffers](docs/runtime.md#text-buffers).
- Streams of text, in both engines. `S30 T"Text"` opens one, and one text is one
  value to `S20`, `S25`, `S15` and `S10`. A host's source gives it a text per
  line, and a sink takes a line per text. See
  [Streams of text](docs/gggsx.md#streams-of-text).
- Seven commands for text, in both engines: `A40` joins values into one text,
  `A41` splits one into many, `A42` cuts or pads to a size, `A45` and `A46` look a
  text up in a list, `A47` reads it as a number, and `A48` gives its length. See
  [gggax](docs/gggax.md).
- `Matrix.readText()` and `writeText()` in TypeScript, and `TextMatrixT` and
  `streamPushTexts()` in C++, for hosts.
- C++ builds can leave text buffers, streams and commands out with `GGGAX_ENABLE=0`.

### Changed

- Text is truthy unless it is empty, in the `A`, `Y` and `N` of `T9` and `T21`.
  No text used to be: `T9 A"x"` never ran its block, and `T9 N"x"` always did.
- `P13` prints numbers as numbers: `P13 A"Lamp: ",1` answers `;Lamp: 1`. They used
  to print as characters by code point, so `P13 V65` answered `;A` and now
  answers `;65`.
- `T1` names the new `Text` storage. It used to fail as an unknown storage.

## 0.7.0 — 2026-12-23

GGGCode 0.7.0 adds streams, queues that pass values between a program and its
host, and limits on the memory and work a program can use. C++ gains `G1`,
`G25` and `G30`, so every conformance case now runs in both engines. A new
fuzzer compares the two engines, and most of the fixes below come from it.

Some existing programs and clients will see different output:

- `G10` and `G25` read `P` and `S` per axis, not as a flat offset and count, on
  buffers of two or more dimensions.
- `G10` and `G25` print most byte storages in another encoding, because the old
  one lost their values.
- Infinity and NaN print as `∞` and `∅`, not `Infinity` and `NaN`.
- `G1` answers with `G30` lines instead of a comment.
- `G40` picks another cell where rounding used to make it read the one before.
- Lines that go past the new limits fail with `F9`.

### Added

- `∅` is NaN, in both engines, and infinity and NaN print as `∞` and `∅`. They
  printed as `Infinity` and `NaN`, which GGG reads as arguments, so a `G10` or
  `G25` answer holding one couldn't be replayed. A client that looks for the
  old words has to look for the symbols. `∅` used to be its code point, 8709.
- Memory limits, in both engines: `maxMemory` for everything a program holds,
  and `maxMatrixMemory`, `maxProcedureMemory` and `maxStreamMemory` within it.
  A command that would go over fails with `OK F9; out of memory`. A procedure
  or block body that doesn't fit is refused whole.
- `machine.reset()`, in both engines, puts a machine back as the host set it
  up, whatever a program has done to it, even in the middle of a long command.
- `maxWork`, in both engines, bounds the work one host line or `poll()` can set
  running: a large kernel, a fold over many axes, or a loop that prints. Past it
  the line fails with `OK F9; too much work`.
- `shouldStop()`, in both engines, lets a host stop a running program, for
  example at a deadline. A custom command that loops calls `machine.work()`.
- `maxAxes` (8) is enforced, in both engines, and C++ has `maxLineLength`
  (65536 characters).
- Destroying a C++ machine frees what its programs made. It never looks at the
  host's matrices, so a host may delete them before the machine or after it.
- `G10 E"0G"` and `G10 E"0I"` print whole numbers as hex bytes and hex digits, in
  both engines, and `G10 E` works in C++. In TypeScript any `E` crashed `G10`.
- `P10 E` sets the encoding that the arguments after it print in, in both
  engines. It takes the same names and indexes as `G10 E`, so `P10 E"0H" V0,1`
  prints `V0H00ff`, and applies to its own line only.
- `T13` reads a procedure back, in both engines. `T13 R"p"` answers with a
  `T-10` header (index, name, line count), then one `T-13` record per stored
  body line, the line as data in a backtick string: `T-13 P0 V\`P10 V1`. Unlike
  `G10` and `G1`, the reply is not replayable: nothing in it runs. To restore a
  procedure, wrap the `V` strings in `T10`/`T0`. A bare `T13` lists every
  procedure as `T-10` headers.
- `RemoteMatrices` (exported from `gggcode/ggggx`) keeps matrices on a local
  machine in step with a remote one over any `Runner`: serial, WebSocket or
  in-process. `list()` reads the remote's buffers, `pull(key)` copies one
  here, `push(key)` sends one there, and `watch(key, ms)` polls `G25` and
  replays each change until stopped. Sync is one-way per buffer. A `map`
  option renames registers on the way in, so several remotes can share one
  machine.
- `G25` MatrixWatch works, in both engines. Each poll answers with replayable
  lines: a `G30` header on the first watch or a shape change, then one `G20`
  per region written since the last poll. `P`/`S` limit a poll to a box.
- `G1` MatrixList answers with one replayable `G30` header per buffer (index,
  name, size, storage) instead of a comment line, so a client can read the
  list or run it to recreate the buffers.
- `G1` and `G30` in C++, so every conformance case now runs in both engines.
- `G30` takes `V` and `G`, in both engines: `V` writes values from the first
  cell after the reshape, the same write as a `G20` with no `P`, and `G1` repeats
  them to fill the buffer. Their place on the line doesn't matter. With no `S`,
  a new buffer gets one cell per value: `G30 L"k" V1,2,1`.
- `G20 G1` (repeat) works in C++ too. As in TS, it must come before `V`.
  `G30` creates a buffer in any storage that has a C++ element type (`Array`
  as the machine's Number, the 8- and 16-bit `Norm`/`UNorm`/`Int` storages
  scaled and clamped as in TS), reshapes one keeping cells by coordinate, and
  renames. A host's own matrix is only reshaped in place, and only when the
  machine allocated its memory; changing its storage, or reshaping memory the
  host aliased, fails with `LimitExceeded` (`F9`).
- A host can lock a matrix (`locked = true`, in both engines) to fix its
  shape and storage: `G30` may still rename it, but any change of size or
  storage fails with `F9; buffer is locked`.
- gggsx streams, in both engines ([spec](docs/gggsx.md)): first-in,
  first-out queues of values. `S30` opens one, `S20` pushes (all or nothing;
  `G1` ends it), `S25` copies its head into a buffer and writes a
  ready/copied/ended status, `S15` drains, `S10` reads it back as a replayable
  `S20`, and `S1` lists streams. Reading never consumes. New failures:
  `StreamNotFound` (`F12`), `StreamOverflow` (`F13`); new limit
  `maxStream` (256). Streams count against `maxStreamMemory`, copying one is
  work, and `reset()` drops them and unbinds the host's sources and sinks.
- Host stream binding: `S30 M"name"` binds a stream to a source or sink the
  host offers. Bytes decode by the stream's encoding (`0G`/`0I`/`0H`/`0J`,
  or decimal text). The CLI's `--pipe` offers stdin and stdout as streams.
  C++ builds can leave streams out with `GGGSX_ENABLE=0`.
- `S8` Describe and the stream rate (`S30 J`), in both engines: `S8` writes a
  stream's description -- available, capacity, ended, rate -- into a buffer,
  the program-facing twin of `S1`. The rate is descriptive metadata (values
  per second, 0 when unset) that survives resets until a new `J` replaces it.
- `example/speak.ggg`: a vowel-only formant speech synth on streams --
  `echo "a i u . o e" | ggg -a -p example/speak.ggg > speech.u8`. The
  example-file test runs it like the CLI's `--pipe`, feeding the phrase and
  draining the sink as the CLI does.
- Cases can list each response in order (`statuses:`) and feed host data
  into streams (`pushes:`), in both harnesses.

### Changed

- Storage types' default encodings now read back exactly: `Uint8` reads as
  `0G`; `Int8`, `Norm8`, `UNorm4` and `Norm4` as decimal. `G10` and `G25`
  without `E` print those storages differently than before; `0H` had been
  losing their values on replay.
- `G10` and `G25` take `P` and `S` as per-axis lists, component-first, like
  `G20` and `G40`: `P` is a box's corner and `S` its size on each axis. An
  axis `S` leaves out runs to the end of that axis, so `G10 R"img" P1 S1`
  reads channel 1 of every pixel. On a 1-D buffer nothing changes. On a 2-D
  or larger buffer, `P` and `S` used to be a flat offset and count; a
  program that relied on that reads a different region now. A box that
  starts past the end of an axis reads nothing (a 1-D `P` past the end used
  to read the whole buffer).
- C++ `G20` reads `P` as a coordinate, as TS does, and `G10`/`G25` print
  coordinate `P`, so replays agree between engines on any shape.
- The command-number convention names `Describe` (8) and `Drain` (15): `S8`
  and `S15` cite the shared `CommandConvention` table, and the unused
  `Output` entry at 15 is gone.

### Fixed

- `G40` takes the right cell when a position is a whole pixel, in both engines.
  Rounding could leave it just below, and `F"nearest"` or a fold then read the
  cell before: a plain `G40 F1` copy of 49 numbers got seven of them wrong, and the
  fixed-point build picked other cells than the rest. Positions are now worked out
  in pixels, and one within a millionth below a pixel counts as that pixel, which
  also goes for the table lookups of `G42`.
- **Malformed values read the same in both engines.** A character that means
  nothing only separates values (`V1#2` is `1,2`). TypeScript dropped the rest of
  the argument and C++ folded it into the number. `2.` is a number, the `e` of
  `1e` with no digits is the next argument's letter, and a range symbol right
  after a hex list only separates, inside a subscript too.
- A hex prefix with no digits ends the value before it: `V1:π0X*5` is 1,2,3
  then 5. C++ gave `5,10,15`, and TypeScript did the same after a subscript
  (`V$r[1]0X:2`).
- C++: a lone sign after a hex prefix, a hex list or a string separates, so
  `V0X+/5` is five zeros, as in TypeScript. It was 5.
- TypeScript: `P10 E`, which wasn't documented, ignored `"0H"`, numbered the
  encodings its own way and kept the last one for later lines. The bare letters
  it took instead (`E"H"`, `E"X"`) are now unknown, which is decimal.
- C++: a number in the `R` of `T10` to `T13` is only an index, as in TypeScript.
  `T11 R0` ran a procedure named `"0"` rather than the first one.
- C++: `E"8"` in `G10` and `G25` is the encoding with index 8, as in TypeScript.
- C++: each `V` of a `G20` starts again from `P`, as in TypeScript, so
  `G20 P0 V1 P2 V5` writes cells 0 and 2.
- C++: a buffer made with no size has no cells. It read as one 0, and copying it
  with `G40` cleared the destination.
- C++: an unknown `F` or `E` number in `G40` to `G42` is the first choice of the
  list, as in TypeScript. C++ sampled the nearest cell.
- TypeScript: `T9` with an `R` that names no buffer dropped the host's later
  lines. They run now, as in C++.
- TypeScript: `G20` with `G` and an empty `V` cleared the buffer.
- TypeScript: a line that writes to a buffer it reads inside a range or subscript
  (`G20 R"i" VK*$i`) reads it first, as in C++.
- C++: a command with only a tab after it (`P10\t`) inside a block made the next
  line do nothing.
- A `G40` or `G42` position that is infinite is far off the edge, and one that is
  NaN is the start, in both engines. Each had its own answer.
- TypeScript: `$i[1|1:/6]`, a coordinate that falls between cells past the last
  one, read as -1.
- C++: a `|` with nothing after it adds no axis: `$m[1|]` is `$m[1]`.
- C++: a range times infinity (`V1:3*∞`, `V:2*∞`) gave NaN for every value after
  a zero start.
- C++: `V"a",:3` is 97 then 0 to 3, a lone `.` separates values (`VK.|3` is 1,3),
  a string in `A`, `Y` or `N` counts as not truthy, and a block no longer keeps
  `OK` lines.
- C++: `G40 T"map"` with NaN for an axis leaves that axis as it is.
- `G20` goes by its last `Q`, as `G40` to `G42` do; C++ failed if any was unknown.
  Values given while `Q` was unknown are not written, and both engines now say so.
- C++: a tab after a unitary or a character ends the value (`VK\t:3`).
- TypeScript: a stray quote where an argument is due (`P10 "V1;2`) hid the comment.
- C++: a subscript with no value in it (`$r[,]`) is the whole buffer, a lone sign
  in one (`$r[1-]`) adds nothing, and `V-,K` is 1.
- TypeScript: a second `P` or `S` in `G10` or `G25` replaces the first, as it does
  everywhere else and in C++. They were joined.
- C++: `T12` with an infinite count overflowed; it now runs until cancelled.
- TypeScript: `G40` from a buffer with no size leaves the target alone.
- C++: the sign of `-Z` went to the next value (`V-ZK` was 0,-1).
- TypeScript: a tab after a subscript (`$r[]\t:2`) ends the value, as any tab does.
- `poll()` runs each due procedure to its end before firing the next, in both
  engines, so one that cancels or reschedules another (`T12`) is heeded in the same
  poll. A rescheduled procedure starts from the next poll. TypeScript fired what
  had been cancelled, and C++ could start the replacement a poll early.
- C++: `T13` and the `D` commands escape control characters in names and text. A
  procedure named `"a\nP10 V5"` put a second line, `P10 V5`, in the reply.
- `T9` drops the fraction of its `R`, as other commands do (TypeScript didn't), and NaN there
  names no buffer (C++ took buffer 0).
- C++: `Q` with NaN is an unknown operator, not the first one, and an axis with NaN
  in it is one NaN even when a later slot replaces it (`V2*∅*1`).
- TypeScript: `G20` fills the box from `P` on axes past the buffer's own too
  (`P0,-1` on a list), and `G41` takes an infinite anchor.
- TypeScript: thousands of axes in one value no longer overflow the stack.
- C++: `Q"round"` rounds a half up, as in TypeScript. `-1.5` gave -2.
- `xor` with infinity gives the same answer in both engines. In C++ NaN counts as
  false, and `min`, `max`, `sign` and `pow` keep it, as in TypeScript.
- TypeScript: how many passes a `T9` may make no longer depends on the lines the
  host sends after it, or on whether the host listens for passes.
- The last `R` of a `G10`, `G20`, `G25` or `G30` counts, in both engines, and
  `R∅` names no buffer. TypeScript preferred an index to a name.
- TypeScript: `G30` with `T0` makes an existing buffer an `Array`. It was ignored.
- C++: a `0X` number can have any length. It kept the first 7 digits.
- C++: a string after a number or a range (`Vπ"a"`) no longer moves that number
  into the next argument.
- C++: `T12` with an interval past the end of the clock never fires early.
- **`G10` and `G25` gave wrong values for most byte storages**, in both engines.
  `Uint8`, `Int8`, `Norm8`, `UNorm4` and `Norm4` read out as `0H`, which only
  holds 0 to 1, so a `Uint8` 5 was sent as 255 and a negative as 0. `Uint8` now
  reads out as `0G` and the others as decimals. `UNorm8` is unchanged.
- A stored value printed and written back lands on the same step. Writes round
  down, so C++'s 6 digits lost a step for half of all `UNorm8`, `Norm8` and
  `Norm16` values, and the fixed-point build lost one reading its own bytes.
- `G25` says when an axis shrank to 1 (`S3,1`), so a copy shrinks too. So do
  `RemoteMatrices` `poll`, `pull` and `push`. `pull` of a name two buffers share
  copies the one `R` means.
- A counted range ends exactly on its end. `0:1/50` ended a hair under 1, and
  as an index named the cell before; in fixed point most did.
- TypeScript: a NaN cell read through a reference gave -1. C++: NaN written to
  a signed integer storage gave its lowest value, and now gives 0 as in TS.
- TypeScript: text that starts no argument no longer drops the rest of its line.
  `T9 V1, 2 R"it"` lost its `R`.
- C++: a range between two references (`$a:$b`) could hold more than
  `maxMemory` while its list of combinations grew.
- C++: a symbol after a space joined the argument before it, so `G30 L"w" S4 π`
  made a 4x3 buffer. It is stray text, as a digit there is.
- `Format()` writes a range's blank slots as blank: `0:2` came out as `0:2*NaN`.
- `G20 G1` and `G30 G1` in TypeScript fill a buffer of more than a million
  cells; they used to stop there and still answer `OK`.
- C++ no longer treats a `;` inside a quoted string as a comment. `P10 V"a;b"`
  printed nothing, and a procedure body holding one was stored cut short at the
  `;`. TS was already right.
- TypeScript engine: a command hook that throws no longer takes down the
  machine. The line fails with the new `CommandFailed` (`F11`), its comment
  carrying the first line of the error message, and the run goes on with the
  next line. Before, the error escaped as an unhandled rejection: `run()`
  never settled and the CLI crashed. The machine also emits a `fail` event
  with the error, for the host to log.
- `G10` read-backs (and `G25` reports) of a 2-D or larger buffer replayed
  into the wrong cells whenever a line's `P` was above 0, which included
  every 128-value chunk after the first. `G20` reads `P` as a coordinate, so
  the replay lines now give one, splitting where a run would wrap an axis
  mid-way. 1-D output is unchanged.
- An `L` on one `G30` stuck to the next `G30` on the same machine, which then
  renamed whatever buffer it addressed.
- `RegionsAdd` dropped regions after a merge, and could lose the start of a
  region it merged into.
- TS `G30 R0 ...` made a new buffer instead of addressing register 0, and
  `G30 R0 L"x"` looked for a buffer `"x"` rather than renaming register 0.
  `R` now always selects; only with no `R` does `L` find the buffer.
- A `G30` reshape copied cells by a coordinate whose first axis could run on
  into the next row, so making a 2x3 buffer 3x2 pulled a neighbour's value
  into each new cell. Cells now survive only where their coordinate is inside
  both shapes; the rest are 0.
- `G30` with an index past the next free register (`G30 R40` with 14
  registers) fails with `BufferNotFound` instead of leaving a gap, and an
  unknown storage fails with `LimitExceeded` instead of throwing.
- TS `G20` wrapped values that ran past the end of its box back round to
  cell 0, so `G20 R0 P2 V7,8,9` on a 3-long buffer gave `8,9,7`. The extra
  values are now dropped, as C++ already did.
- Bugs found by the new fuzzer (`npm run fuzz`), in both engines unless noted:
  - **Crashes and hangs.** C++ died on an all-digits name too long for an int and
    on deeply nested subscripts. Both engines could hang on a `G40`, `G41` or
    `G42` whose `S` was huge, and TS on `$r[0:∞]`. Regions are now clipped to the
    buffer, and C++ has a `maxValues` limit as TS does (65536 values per line, then
    `F9`), which subscripts count against too.
  - **Memory limits.** `G30` checks the whole resulting size, axes it keeps
    included, and the C++ size no longer wraps round to a small one. The buffer a
    `T9`/`T11` iteration makes obeys `maxRegisterSize` and `maxRegisters`.
  - C++ ran a command twice when a comment followed it: `T11 R"p" ; x`.
  - TS names such as `constructor` and `__proto__` found JavaScript's own
    properties, and could change every object in the host. They are plain names now.
  - Quoted strings read JSON escapes the same way in both engines. A string
    ending in `\\` was lost in TS, and C++ kept every backslash.
  - `P13` can no longer forge a reply: a line break in its text prints as a space.
    A number that is no code point prints as U+FFFD.
  - C++ backtick strings were dropped. C++ subscripts read constants, hex and
    exponents. `X0Y1`, `V0-1`, `0XF-1` and `L"k" S:2` no longer lose a value.
  - C++ gave NaN for a range with a count of 1 and read out-of-range numbers
    differently per CPU. `G40` pooling took an extra sample when rounding
    left the footprint just over a whole number.
  - TS drifted off the end of a stepped range, kept a `G10 E` for later reads,
    could not shrink a trailing axis to 1, dropped the host's own lines on a queue
    overflow, and read a source with fewer axes than its destination as NaN.
  - A command stopped part way through a line put its status on that line
    (`V1,2OK F9`), where a host can't see it. The status now starts a new line.
  - `P10.7` no longer runs `P10` in C++, and `<` is an exclusive range in TS.

## 0.6.0 — 2026-12-16

GGGCode 0.6.0 adds `G42` MatrixMap, a lookup-table command with one or more
lookup axes, in both engines. It also fixes eight bugs. Two of them change
output for existing programs. `G40` now interpolates and pools correctly
along two or more axes, so 2-D linear and mean results differ from 0.5.
Some malformed input that used to be dropped, or read differently by the two
engines, now parses the same way in both; six of the fixes are of this kind.

### Added

- `G42` MatrixMap, in both engines: look each source value up in a table
  register and write the result at the same coordinate -- thresholds,
  curves, palettes and rule tables. `T` sets how many lookup axes the table
  has (default 1), so `T2` reads a 2-D table at a position made of two source
  values and `T3` a 3-D one. `V` maps value ranges onto the table, one
  `lo,hi` pair per lookup axis (default: a value is its own index); `F` is
  linear (default; bilinear and trilinear on 2-D and 3-D tables) or nearest
  (the cell at or below), and `E` handles values off the table, with hold as
  the default; both are per lookup axis. A table may have one block per
  destination channel: one source position then reads every channel (a
  palette), and a source with a position per channel reads each channel at
  its own. The source may be the destination. The Game of Life example now
  runs one `G41` and one `G42` per generation instead of seven commands.

### Fixed

- `G40` interpolated or pooled wrongly whenever it combined texels along two
  or more axes at once, in both engines. The sampler moved its shared position
  onto each texel it read and left it there, so after the first neighbour on
  an outer axis the inner axes read from a whole texel index instead of their
  real (fractional) position. A 2-D linear magnify of a linear ramp came out
  bent (the centre of the 3x3 case read 2.75 instead of 3), and mean pooling
  mixed in the wrong cells. Each axis now puts its coordinate back after
  reading. Three conformance cases and the unit tests had the wrong values
  written in; they now expect the right ones.
- An out-of-range `D` in `G40`/`G41` killed the process instead of failing the
  command. `D` counts the leading channel axes, so it has to fit inside the
  destination's dim list, and nothing checked it: a negative `D` threw in
  TypeScript (a negative-length array) and aborted C++ (`std::length_error`),
  so one mistyped argument rebooted the firmware and dropped every queued
  line, while a `D` past the end threw in TypeScript and quietly did the wrong
  thing in C++ (a full copy for `G40`, zeros for `G41`). Both engines now fail
  the command with `BlitFailed` (`F8`), leaving the destination untouched.
- Whitespace inside a value stream was handled differently by the two engines,
  and TypeScript silently dropped data: a tab ended the parse in TypeScript
  (`V1,<tab>2` gave just `1`) while C++ carried on, and C++ resumed a list when
  a comma followed a space-ended argument (`V1 ,2` gave `1,2`, though a space
  ends the argument). Both engines now ignore tabs and other non-space
  whitespace inside the value stream -- it ends the current value and the list
  carries on, the same way a sign does -- and a space still ends the argument,
  with a comma after it no longer resuming the list. The comma that follows a
  closing quote (`E"a","b"`) still delivers both strings.
- C++ silently dropped string arguments to `P10`, the print-numbers command,
  while TypeScript echoes the code point of each character (`V"abc"` is
  `V97,98,99`): the C++ command had no string hook, so `P10 V"abc"` returned
  only `OK`. C++ now decodes the quoted string -- quoted strings reach the
  command as raw UTF-8 bytes -- and prints each character's code point, under
  the argument code as before. Like TypeScript, the argument code prints once
  per argument, so an empty string still prints its code (`V""` is `V`).
- A value that started with a range symbol parsed differently in the two
  engines, and TypeScript dropped the whole line: a leading `:` had no number
  to bind to, so `V:2` ended the parse and killed the rest of the line, while
  C++ routed the bound into the wrong slot (`V:2` became the point `2`,
  `V0|:2` became `0|2`, `$m[:2]` read the bare index 2). A symbol with no
  number before it now writes a blank component in both engines -- the slot
  keeps the symbol routing aligned, and a blank start resolves as 0 like any
  omitted component -- so `V:2` and `V0|:2` both sweep `0,1,2`, the open forms
  `V:|2` and `V0:|2` stay the point `2` without a register, and subscripts
  follow (`$r[:2]` is indices 0..2, `$m[0|:2]` a partial column). A symbol
  after a token that ended its own expression -- a hex list's last group, a
  closing quote -- still separates rather than opening a range, so
  `V0G0A:5` remains `10,5`.
- C++ dropped everything after a closing quote up to the next argument, unless
  a comma came first, while TypeScript carried the value list on: `V"a"5`
  printed only `97` instead of `97,5`, and `V"a""b"`, `V"a"$r` and `V"a"K`
  lost their second value. A value right after a closing quote now continues
  the list in C++ too.
- After a hex group or a string, a tab followed by a range symbol parsed
  differently in the two engines: `V0G0A<tab>:5` gave `10,0,1,2,3,4,5` in
  TypeScript but `10,5` in C++. The tab separates values the way a comma does,
  so C++ now opens the same blank-start range as after `V0G0A,:5`.
- In TypeScript, a sign with no value after it ended the parse and dropped the
  rest of the line (`V-:2` and `V-,2` printed nothing). Both engines now drop the
  lone sign and carry on, so `V-:2` is `0,1,2` and `V-,2` is `2`, as C++
  already gave.

New conformance cases pin the refused dimensions (blit, convolve), the
in-list whitespace rules, string arguments to `P10` (print), values and
symbols after a closing quote, tabs before a range symbol, lone signs, and
ranges and subscripts with a leading or blank-start symbol.

## 0.5.1 — 2026-12-14

GGGCode 0.5.1 fixes two bugs in the C++ engine. Neither changes what valid
input means.

### Fixed

- Writing to a matrix with fewer coordinates than it has dimensions (a 2-D
  coordinate on a 3-D buffer) read past the end of the coordinate in C++, so
  the write could land in the wrong place. Missing trailing coordinates now
  count as 0, as they already did for brace-list coordinates. This is what
  made the C++ tests abort on Linux since 0.4.0.
- Fixed-point `Rand` overflowed when the number type works in 32 bits (Q8.8),
  and returned garbage. It could also return exactly 1 in any fixed-point
  format. It now gives a value in [0, 1) in every format, as the float engine
  does.

## 0.5.0 — 2026-12-14

GGGCode 0.5.0 adds `G41` MatrixConvolve and labels and jumps inside blocks, in
both engines. It also changes how some input reads: a sign before a hex value
now negates it (`V-0X1F` is -31, where it used to read as `V0` followed by new
arguments), and an empty list item no longer drops the rest of the list
(`V1,,2` is `1,2`, where TypeScript used to give `1`). The build scripts now
run on Node with tsx, so Bun is no longer needed.

### Added

- Labels and jumps inside blocks, in both engines. `T20 L"x"` marks a place in
  the running block; `T21 R"x"` jumps to it, forward or back, and takes the
  same `A`/`Y`/`N` conditions as `T9`, so a conditional jump back is a loop. A
  block is a procedure run, the half of a conditional that ran, one iteration
  pass or one async fire. Only the block's own labels are targets, never one
  inside a nested block, and the first match wins. Outside a block both fail
  with `F4`; a missing label fails with the new `LabelNotFound` (`F10`). Jump
  loops count against the work budget like any machine work; lines passed
  over on the way to a label are free.
- `G41` MatrixConvolve, in both engines. It slides a kernel buffer (`M`) over a
  source (`R`) into a destination (`W`); the kernel's dims are its size, and
  kernel axes past its rank count as size 1, so 1-D kernels make separable
  passes. It is correlation (no flip). `T` picks the mode: `add` (default
  weighted sum), `normalized` (divided by the weight of the taps that took
  part), `min` or `max`; zero weights are skipped, so a 0/1 kernel is a mask.
  `V` sets the kernel anchor (default the centre). `P`/`S`/`D`/`Q`/`E` work as
  in `G40`, except that the zero edge (`E3`) leaves outside taps out instead of
  reading 0. Convolving into the source or kernel, or a normalized kernel whose
  weights sum to 0, fails with `BlitFailed` (`F8`). C++ fixed-point builds
  keep the sums in the number's wide integer and clamp once at the end, so a
  partial sum that leaves the range does not change a result that fits.
  Conformance cases that use a command C++ lacks can now be left out of the
  C++ suite by command (`CXX_MISSING_COMMANDS`), not only by subsystem; the
  list is empty. The conformance fixtures gain zeroed kernel and scratch
  registers (`k`, `kx`, `ky`, `k1`, `bt`, `cs`, `cd`) in both harnesses.

### Changed

- The build scripts run on Node with the `tsx` devDependency instead of Bun,
  so the repository no longer needs Bun. `npm run check:bun` is gone with it:
  the trap it guarded against, a skipped Bun install that let every build step
  "pass" without running, cannot happen with tsx.

### Fixed

- The C++ work budget counted callback queue items (iteration register
  writes) as well as lines, so it could trip earlier than TS. It now counts
  lines only, as TS does.
- A sign before a hex value negates it, in both engines: `-0X1F` is -31,
  `-0I5A` is -5,-10 and `-0H80` is -0.502. Before, the sign broke the line
  apart: `V-0X1F` read as `V0` followed by new arguments `X1` and `F`, with
  no error. A negated value formats back out as a decimal.
- An empty item in a value list stopped the TS parser, so every value after
  it was silently lost: `V1,,2` gave just `1`. An empty item is now skipped
  and the list carries on (`V1,,2` gives `1,2`, `V,1` and `V1,` give `1`), as
  it already did in C++. A comma straight after an open range (`V2:,9`) no
  longer drops the rest of the list either.

## 0.4.0 — 2026-12-10

GGGCode 0.4.0 lets a reference stand in for any number, inside a subscript or
in a plain value list, reads multi-axis subscripts by coordinate, and makes
floating point the C++ default again.

### Added

- Command metadata can publish command-relative source snippets. `D1` and `D4`
  emit them as `D-45` records with a `B` owner, quoted `V` source, and separate
  `A` explanation.
- `gggcode/gggtx` exports flow control on its own: `Machine`, `GGG`, `Hooks`
  and `gggtxFlowCommands`, without the graphics, PNG or stream code. The main
  entry now also exports `gggtxFlowCommands`, `gggtxCodes` and `GXCommands`.
- A reference can stand anywhere a number can inside a subscript: an index
  (`$r[$i[0]]`), a range start, end, step or count (`$r[$i[1]:$i[0]]`), or an
  axis of a coordinate (`$m[0|$x|$y]`), in `$m@[...]` too and nested to any
  depth. A reference that yields several values gives one index, range or
  coordinate per value: `$r[$i]` reads one cell per value of `i`.
- A reference can also be a range bound or axis in a plain value list:
  `V0:$n` counts up to the value in `n`, `V0:4/$c[0]` takes its count from
  `c`, and `V1|$x` adds as `V1|2` does. `V0:$i` gives one range per value of
  `i`. A reference straight after a number or subscript is a new value
  (`V5$r[1]` is `5,20`).
- `npm run check:bun` checks that npm's `bun` works, and every script with a
  `bun` step runs it first. A `bun` devDependency installed without its
  postinstall is an empty placeholder that let those steps "pass" without
  running; repair it with `npm rebuild bun`.

### Fixed

- A buffer of one value (`G30 S1`) is allocated; before, it stayed empty and
  writes to it were lost.
- A list goes on after a subscripted reference: `V$r[0],7` gives `10,7`, not
  `10`. A nested subscript closes properly too (`$a[$b@[1|1]],7`).
- C++: a nested subscript is read whole. `$r[$i[0]]` read `$r[0]`, because the
  subscript ended at the first `]` and the inner reference was dropped.
- C++: a hex value can bound a range. `V0x2:5` swept `2..37` (the end was
  read as more hex digits), `V2:0x5` read its `x` as a new argument, and
  `V0x2,K` pushed the hex value twice (`2,1,2`). A signed end such as the
  `-2` in `V1:-2` is read as the range's end, as in TS.

### Breaking changes

- Multi-axis subscripts read by coordinate, as the glossary always said. In
  both engines `$m[x|y]` reads the cell at (x, y) using the matrix's own
  dimensions and strides; before, it added the coordinates at stride 1
  (`$m[1|1]` read index 2). `$m[S]` now reads exactly the cells whose offsets
  `$m@[S]` gives:
  - an open axis sweeps that axis, so `$m[0:|y]` is a row and `$m[x|:]` a
    column (`$m@[0:|y]` used to pin to one point);
  - a coordinate outside its axis, or a flat index outside the matrix, names
    no cell, in `$m@[...]` too, instead of spilling into the next row.
- A blank end or start next to `|` keeps its axis open (`0:|1`, `:|1`). The
  TS parser lost the open mark, and the C++ subscript parser ran the axes
  together.
- The default C++ numeric traits are float-first again: `ggg::DefaultTraits`
  now resolves to `ggg::FloatTraits`. Fixed-point runtimes remain available
  explicitly through `FixedTraits` and the named fixed presets, or build-wide
  with `-DGGG_DEFAULT_TRAITS=::ggg::FixedTraits`.

## 0.3.0 — 2026-07-29

GGGCode 0.3.0 makes the language self-describing, freezes compact operator
values, and turns the C++ port into a configurable embedded runtime with a
fixed-point default.

### Breaking changes

- Scalar operator values are now an explicit, frozen `0..57` wire enum. Numeric
  `Q` users must use the new values published by `D5`; named operators remain
  supported. Unknown operators now fail instead of silently becoming `set`.
- `clamp` consistently applies where the incoming mask is zero, and `hypot` is
  consistently binary as `hypot(current, incoming)` in TypeScript and C++.
- The CLI PNG option is now `-o` / `--output`; the former `--image` spelling is
  removed.
- The default C++ numeric traits use signed Q16.16 fixed point. Floating-point
  runtimes remain available through `FloatTraits` and `DoubleTraits`.

### Added

- Structured language self-description:
  - `D1` describes the complete language.
  - `D2` emits stable grammar rules and valid/invalid source examples.
  - `D4` lists command and result-record schemas.
  - `D5` lists enum and live-reference domains.
  - Results are GGG records (`D-20`, `D-21`, `D-40`–`D-42`, `D-50`, `D-51`),
    not comments.
- A shared enum repository used by TypeScript metadata, generated C++ headers,
  command argument domains, and self-description.
- C++17 numeric traits, named fixed-point presets, GLSL-style fixed math,
  integer CORDIC trigonometry, and scalar/component matrix accessors.
- C++ compile-time subsystem gates: `GGGPX_ENABLE`, `GGGGX_ENABLE`,
  `GGGTX_ENABLE`, `GGGDX_ENABLE`, `GGGGX_TRIG_ENABLE`, and
  `GGGGX_CORDIC_ENABLE`.
- G40 `offset` transform mode and compact numeric transform/operator selection.
- T9 iteration writes at an optional matrix offset selected by `P`.
- Sequenced PNG output templates such as `frame-%04d.png`.
- A complete Conway's Game of Life example.

### Verification and documentation

- TypeScript and C++ share 153 generated conformance cases.
- C++ feature-configuration probes verify documentation and math feature gates.
- New protocol, C++ runtime, glossary, command, and case documentation.

[0.7.0]: https://github.com/koopero/GGGCode/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/koopero/GGGCode/compare/v0.5.1...v0.6.0
[0.5.1]: https://github.com/koopero/GGGCode/compare/v0.5.0...v0.5.1
[0.5.0]: https://github.com/koopero/GGGCode/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/koopero/GGGCode/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/koopero/GGGCode/compare/v0.2.1...v0.3.0

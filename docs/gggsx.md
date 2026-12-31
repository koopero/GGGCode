# gggsx — stream extensions

> **Status:** the commands and [host binding](#host-binding) run in both
> engines: the TypeScript reference (`ts/gggsx/`) and C++
> (`cxx/include/StreamCommands.h`). The cases in
> [`cases/stream.yaml`](../cases/stream.yaml) are the executable form of this
> spec, and both engines pass all of them.

A **stream** is a first-in, first-out queue of values. Its job is to turn data
that arrives in whatever chunk sizes the producer chooses into frames of the
size the program wants, and to let a program look at more data than it
consumes, so it can work on a sliding window.

```ggg
G30 L"window" S16,16           ; 16 rows of 16 values
G30 L"ok" S3                   ; S25 status: ready, copied, ended
S30 L"gggin" S1024             ; a stream of up to 1024 values

T10 L"rows"
  T20 L"top"
  S25 R"gggin" W"window" H"ok" ; peek: copy the head into the window
  T9 A$ok[0]                   ; the window filled
    ; ...use the window: G41, G42, P10...
    S15 R"gggin" S16           ; drain one row; the other 15 stay for next time
  T0
  T21 R"top" A$ok[0]           ; more rows already waiting? go again
T0
T12 R"rows" S0                 ; run on every host poll
```

## Principles

1. **Streams hold values.** Bytes appear only where a host binding meets the
   outside world, and an encoding (`E`) says how they turn into values. Every
   count in gggsx (capacity, peek, drain, status) is in values.
2. **Reading never consumes.** `S10` and `S25` copy from the head and leave
   the stream as it was. Only `S15` removes values. Peeking more than you drain
   is how a sliding window works.
3. **No new control flow.** `S25` writes a status buffer. Branching and looping
   stay with `T9`, `T21` and `T12`, so `gggtx` does not know streams exist.
4. **Offsets are relative to the head.** Position 0 is always the oldest value
   still in the stream; the ring underneath is never visible.
5. **Mirror ggggx.** Command numbers follow the G convention, and addressing
   follows the register rule: `R` selects, `L` only names.

## Stream registers

Streams are their own register class, like procedures. `R0` or `R"s"` selects
a stream, `L"s"` names one on `S30`, and stream names never collide with
buffer or procedure names. There is no `$` reference to a stream; copy it into
a buffer with `S25` to read its values.

A stream has:

| property | meaning |
| --- | --- |
| capacity | most values it can hold, fixed when it is opened |
| available | values currently held |
| ended | no more values will arrive; set by `S20 G1` or the host |
| rate | values per second it carries, 0 when unset (`S30 J`); descriptive only |
| storage | how values are stored (`ggggx.storage`), as for `G30` |
| encoding | how host bytes map to values (`ggggx.encoding`) |
| binding | optional host source or sink name |

### Streams of text

`S30 T"Text"` opens a stream that holds a text in each place, of any length, and
`T"Text(16)"` one whose texts are at most 16 bytes of UTF-8, as for a
[text buffer](runtime.md#text-buffers):

```ggg
S30 L"log" T"Text" S8
S20 R"log" V"door open","fan on"
S10 R"log"                     ; S20 R0 V"door open","fan on"
```

- One text is one value, however long, in every count: capacity, peek, drain and
  status.
- `S20` takes only texts. A number fails with `OK F9; not text`, and a text over the
  longest length with `OK F9; text too long`. Either way nothing is pushed.
- `S25` copies texts into a text buffer. Text and numbers don't mix there either:
  `OK F9; text and numbers don't convert`. If one text is too long for the
  window, none are copied. The status buffer `H` always holds numbers.
- `S10` always quotes text, whatever `E` asks for, and starts another `S20` line after
  about 4096 bytes of it.
- A host's bytes are [lines](#host-binding), whatever `E` says.
- A text takes stream memory until it is drained.

In a stream of numbers, a text in `V` is still its characters' code points, as `P10`
prints them.

## Commands

| command | name | mirrors | summary |
| --- | --- | --- | --- |
| `S1` | List | `G1` | List streams. |
| `S8` | Describe | — | Write a stream's description into a buffer. |
| `S10` | Read | `G10` | Emit the stream's contents as a replayable `S20`, without consuming. |
| `S15` | Drain | — | Remove values from the head. |
| `S20` | Push | `G20` | Append values at the tail. |
| `S25` | Peek | `G25` | Copy the head into a buffer and write a status. |
| `S30` | Open | `G30` | Create or reset a stream. |

`S15` keeps the number from the original sketch, and the convention now says
so: the shared `CommandConvention` table names 15 `Drain` (its old `Output`
entry, which nothing used) and 8 `Describe`, so `S8` and `S15` cite the shared
table like the rest of gggsx.

### S30 — open

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream to reset (index or name) |
| `L` | string | name to give the stream |
| `S` | number | capacity in values (default `limits.maxStream`, 256) |
| `T` | enum `ggggx.storage` | storage type (default unbounded numbers) |
| `E` | enum `ggggx.encoding` | encoding for a host binding (default from `T`) |
| `J` | number | rate in values per second for `S8` to report (0: unset) |
| `M` | string | host source or sink to bind (see [Host binding](#host-binding)) |

- `S30 L"s"` with no `R` selects by the name being assigned, as `T10` does, so
  running it twice resets the same stream rather than making two.
- Opening a stream that exists empties it and clears **ended**. Capacity,
  storage, encoding and rate change only if given: a reset keeps the rate
  until a new `J` replaces it.
- The rate is descriptive: it never changes what the stream holds or how it
  moves, and a host that knows the device's real rate can report the same
  number a program declares. A fixed-point machine ([C++](cxx.md)) holds
  numbers to `32767.99998`, so a rate above that reads as infinity there.
- A capacity above `limits.maxStream` fails with `LimitExceeded` (`F9`)
  and, as for a `G30` that is too large, stops the run.
- `M` binds the stream to a source or sink the host offers; see
  [Host binding](#host-binding).

### S20 — push

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream (index or name) |
| `V` | number list | values to append, in order; texts for a stream of text |
| `G` | boolean | end the stream after these values |

- **A push is all or nothing.** If the values do not all fit in the free
  space, nothing is appended and the push fails with `StreamOverflow` (`F13`).
  Half a frame in the stream would shift every later frame, so partial pushes
  are not allowed. An ended stream has no free space.
- Values pass through the stream's storage like a `G20` write into a buffer of
  the same storage type (clamped or quantized the same way).
- `V` is decoded by the line parser before `S20` sees it, so the stream's
  encoding plays no part: `V0G0102` and `V1,2` push the same values.
- `S20 R"s" G1` with no `V` just ends the stream.

### S25 — peek

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream (index or name) |
| `W` | reference | window buffer to fill (index or name) |
| `H` | reference | status buffer (index or name); optional |
| `P` | number | offset from the head to start at (default 0) |

- Copies `copied = min( window size, available − P )` values, starting `P`
  values after the head, into the window's flat cells from 0. Window cells past
  `copied` keep their old values.
- Writes up to three cells of the status buffer, as many as it has:

  | cell | value |
  | --- | --- |
  | `$ok[0]` | **ready**: 1 if `copied` equals the window size, else 0 |
  | `$ok[1]` | **copied**: how many values were copied |
  | `$ok[2]` | **ended**: 1 if the stream has ended, else 0 |

  **ready** is computed here because the language has no comparison
  operators; it is the value `T9 A` and `T21 A` test.
- Never consumes. A missing stream fails with `StreamNotFound` (`F12`); a
  missing window or status buffer fails with `BufferNotFound` (`F5`).

### S8 — describe

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream (index or name) |
| `W` | reference | buffer to fill (index or name) |

Writes the stream's description into the buffer's flat cells from 0, as many
as the buffer has:

| cell | value |
| --- | --- |
| `$d[0]` | **available**: values currently held |
| `$d[1]` | **capacity**: most values it can hold |
| `$d[2]` | **ended**: 1 if the stream has ended, else 0 |
| `$d[3]` | **rate**: values per second from `S30 J`, 0 when unset |

**ended** is computed here because the language has no comparisons; **rate**
is reported as declared. The name is not a cell -- strings in cells would make
the layout variable-length, and names stay in `R`, `L` and `S1`. `S8` is the
program-facing twin of `S1`: the same facts, in cells a `T9` can test instead
of comment lines a human reads. Never consumes; a missing stream fails with
`StreamNotFound` (`F12`), a missing buffer with `BufferNotFound` (`F5`).

The letter `J` is free across the language -- it appears only as the `0J`
hex-list prefix, never as an arg glyph -- as any free letter would.

### S15 — drain

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream (index or name) |
| `S` | number | how many values to remove (default all) |

Removes `min( S, available )` values from the head. Draining more than the
stream holds is not an error; it empties the stream. Draining does not clear
**ended**.

### S10 — read

| arg | kind | meaning |
| --- | --- | --- |
| `R` | reference | stream (index or name) |
| `P` | number | offset from the head (default 0) |
| `S` | number | how many values (default the rest) |
| `E` | enum `ggggx.encoding` | output encoding, as for `G10` |

Emits `S20 R<index> V…`: a push that rebuilds the same contents in an empty
stream, as a `G10` read replays as a `G20` write. An empty selection emits no
`S20` line. It never consumes; it exists for inspection, debugging and
conformance tests.

### S1 — list

Emits an `S-1` header and one comment line per stream, in the style of `G-1`:

```text
S-1 ; List streams
; 0|"gggin": 48/1024
; 1|"tail": 0/16 ended
```

## Failures

Two codes join the shared table:

| code | name | when |
| --- | --- | --- |
| `F12` | StreamNotFound | `R` names no stream |
| `F13` | StreamOverflow | a push does not fit, or the stream has ended |

## Scheduling

gggsx adds no triggers. A program drains its streams from a procedure the host
runs: `T12 R"rows" S0` on every poll, or on an interval. A host poll may find
several frames waiting, so the usual body loops with `T21` back to its top
while `$ok[0]` holds. That loop is bounded by `maxQueue` like any other
machine work; frames it doesn't reach are still there on the next poll.

## Host binding

`S30 M"name"` binds a stream to a source or sink the host offers. The host
decides which names exist; `S30` with a name it doesn't offer fails with
`StreamNotFound` (`F12`). A name holds one stream: binding it again moves it.
`S30` without `M` keeps a stream's binding. The TypeScript host API is in
`ts/gggsx/StreamHost.ts`:

```typescript
offerStream( machine, "input", "source" )
offerStream( machine, "output", "sink" )
streamPush( machine, "input", bytes )   // -> false: nothing taken, try again later
streamEnd( machine, "input" )
streamPull( machine, "output" )         // -> Uint8Array, drained
```

The machine emits `StreamEvents.Bind` when a program binds a name, and
`StreamEvents.Sink` when a program pushes into a sink, so a host can start
reading a source or pull from a sink as soon as it matters.

The C++ API in `cxx/include/StreamCommands.h` has the same shape. The two
events are virtual methods a host's machine overrides, as it does `write()`:

```cpp
ggg::offerStream( &machine, "input", false );   // false: a source
ggg::offerStream( &machine, "output", true );   // true: a sink
ggg::streamPush( &machine, "input", bytes, size );
ggg::streamPushText( &machine, "input", "1,2,3\n" );
ggg::streamPushTexts( &machine, "input", { "door open" } );   // for a stream of text
ggg::streamEnd( &machine, "input" );
ggg::streamPull( &machine, "output", out );     // appends to a std::vector<uint8_t>

void onStreamBind( const ggg::String &name, bool sink ) override;
void onStreamSink( const ggg::String &name ) override;
```

**Sources.** A host push is all or nothing, like `S20`: if the decoded values
don't all fit, nothing is taken and `streamPush` returns false. Nothing about
the stream changes, so the host can split the data or retry the same data
after the program has drained some. Bytes decode with the stream's encoding,
which defaults from its storage type:

| `E` | one source byte gives | byte `0x80` |
| --- | --- | --- |
| `0G` | 1 value, raw | `128` |
| `0I` | 2 values, raw nibbles, high first | `8`, `0` |
| `0H` | 1 value, normalized | `128/255` |
| `0J` | 2 values, normalized nibbles | `8/15`, `0` |
| `V` (decimal) | text; a value each time a number completes | `0.5,` → `0.5` |

- **Decimal** text separates numbers with commas or whitespace and reads each
  as a value in a `V` list, so `0X10`, `K`, `π` and hex lists like `0G0a0b`
  work. A number
  cut off at the end of a push, or a UTF-8 character split across two, waits
  for the next push. A token that isn't one whole number, such as `abc`, `2x` or
  the range `1:3`, is skipped.
- A string pushed by the host is always decimal text, and an array of numbers
  goes in as values, whatever the encoding.
- **A stream of text** takes bytes or a string as lines, one text to a line, ended by
  LF or CRLF. A line cut off at the end of a push waits for the rest, and `streamEnd`
  reads it as it stands. A line over the stream's longest length is skipped, as is
  one over `limits.maxLineLength` in a stream without one. An array of strings goes in
  as values, line breaks and all.
- `streamEnd` reads a number still waiting for a delimiter, then marks the
  stream ended (status cell 2 of `S25`).

**Sinks.** `streamPull` drains the stream and encodes what it took:

| `E` | bytes out |
| --- | --- |
| `0G` / `0H` | one byte per value, floored and clamped as `G10 E` does |
| `0I` / `0J` | one byte per two values; an odd last value waits for its pair |
| `V` (decimal) | one value per line |
| a stream of text | one text per line, as it is: a line break inside one gives two lines |

**Default encodings.** A stream with no `E` uses its storage type's encoding,
the same one `G10` uses. These are chosen so every value the storage holds
reads back exactly: UNorm8 is `0H`, Uint8 is `0G`, and the signed and scaled
types (Int8, Norm8, UNorm4, Norm4, Norm16) are decimal.

**The CLI.** `ggg --pipe` (`-p`) offers `stdin` as a source and `stdout` as a
sink, and sends protocol output (`OK` lines and the rest) to stderr so stdout
carries only stream bytes. The program must come from a file, since stdin
carries the data.

```ggg
; invert.ggg: 255 - x for every byte, in rows of 4
G30 L"row" S4
G30 L"ok" S3
S30 L"in" M"stdin" E"0G" S256
S30 L"out" M"stdout" E"0G" S256
T10 L"step"
  T20 L"top"
  S25 R"in" W"row" H"ok"
  T9 A$ok[0]
    G20 R"row" Q"rsub" G1 V255
    S20 R"out" V$row
    S15 R"in" S4
  T0
  T21 R"top" A$ok[0]
T0
T12 R"step" S0
```

```bash
ggg -a -p invert.ggg < frames.raw > inverted.raw
```

The CLI reads stdin only once a program binds it, and pauses it while the
stream is full. It exits once stdin has ended and the stream is drained, or a
poll leaves it unchanged: a tail too short for the program's frames would
otherwise keep an unbounded `T12` running forever.

**Testing.** A case lists host pushes next to its polls. Each push lands just
before the poll at its time, and every source a case names is offered before
its program runs:

```yaml
polls: [ 0, 1 ]
pushes:
  - { at: 0, source: input, bytes: "01 0f c8" }
  - { at: 1, source: input, text: "7,8", end: true }
```

Sinks are covered by unit tests (`ts-test/gggsxHost.test.ts`, and the
`test_stream_host_*` tests in `cxx/test-pio/test_ggg.cpp`), since a case sees
only the protocol output.

## Limits and the C++ port

- `limits.maxStream` (default 256 values) caps any one stream's capacity, and
  generates into the C++ limits like `maxQueue`.
- `limits.maxStreamMemory` caps the bytes all streams take together. An `S30`
  that would go over fails with `OK F9; out of memory` and leaves the streams
  as they were. A new size or storage needs room for the old and the new ring
  at once. See [Memory limits and reset](runtime.md#memory-limits-and-reset).
- Opening, pushing, peeking and reading cost a unit of `limits.maxWork` per
  value. A command that would go over fails before it changes anything.
- `machine.reset()` drops every stream. What the host offered stays on offer but
  is bound to nothing, so `streamPush` returns false until a program binds a
  stream again.
- In C++ a stream is a fixed-capacity ring over the existing matrix storage
  classes, so a `T"UNorm8"` stream costs one byte per value.
- `GGGSX_ENABLE` turns streams on or off in a C++ build. It follows
  `GGGGX_ENABLE` by default, and needs it: streams read into and report
  through buffers.

## Failure cases with setup

A failure case often needs setup lines that answer `OK` before the line that
fails. Such a case lists every response in order, `statuses: [ OK, OK, OZ, OK ]`,
instead of one `status`. Both engines' harnesses accept it.

## Open questions

- **Status letter:** `H` is free across ggggx and reads as nothing else; any
  free letter works.
- **Derived cells for `S8`:** `free` (0 when ended) or a ready-style cell, if
  a case needs them; the language has no arithmetic to derive them.
- **Ending with `G`:** `S20 G1` reuses `G` as a boolean the way `G20` does for
  repeat. A separate command would also work.
- **Multi-axis windows:** `S25` fills a window in flat order, so a 16×16
  window is 16 rows of 16. Whether `P` or a `D` argument should ever address
  stream positions in rows is left until a case needs it.

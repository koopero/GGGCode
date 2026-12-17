# Changelog

## Unreleased

### Added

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
- Labels and jumps inside blocks, in both engines. `T20 L"x"` marks a place in
  the running block; `T21 R"x"` jumps to it, forward or back, and takes the
  same `A`/`Y`/`N` conditions as `T9`, so a conditional jump back is a loop. A
  block is a procedure run, the half of a conditional that ran, one iteration
  pass or one async fire. Only the block's own labels are targets, never one
  inside a nested block, and the first match wins. Outside a block both fail
  with `F4`; a missing label fails with the new `LabelNotFound` (`F10`). Jump
  loops count against the work budget like any machine work; lines passed
  over on the way to a label are free.

### Changed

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

### Fixed

- The C++ work budget counted callback queue items (iteration register
  writes) as well as lines, so it could trip earlier than TS. It now counts
  lines only, as TS does.
- `G10` read-backs (and `G25` reports) of a 2-D or larger buffer replayed
  into the wrong cells whenever a line's `P` was above 0, which included
  every 128-value chunk after the first. `G20` reads `P` as a coordinate, so
  the replay lines now give one, splitting where a run would wrap an axis
  mid-way. 1-D output is unchanged.
- An `L` on one `G30` stuck to the next `G30` on the same machine, which then
  renamed whatever buffer it addressed.
- `RegionsAdd` dropped regions after a merge, and could lose the start of a
  region it merged into.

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

[0.4.0]: https://github.com/koopero/GGGCode/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/koopero/GGGCode/compare/v0.2.1...v0.3.0

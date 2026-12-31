# GGGCode

GGGCode (General Golly Gee Code) is a small, extensible command language for
numeric and image-buffer work, sent as plain text one line at a time. It keeps
the shape of G-Code, the line format CNC machines and 3D printers read, and
replaces G-Code's single decimal numbers with a richer value language.

There is a TypeScript reference implementation (`ts/`) and a C++17 port
(`cxx/`) small enough for microcontrollers such as the ESP32. The two are kept
in step by a shared conformance suite.

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G40 R"source" W"dest" T"box" M2.5,-0.5,0,3 F1
G10 R"dest" ; -> 3,2,1,6,5,4,9,8,7
```

![A 3×3 grid of 1 to 9 copied into a second grid, mirrored left to right](docs/img/blit_box_flip_x.svg)

This program makes two 3×3 buffers, fills the first with 1 to 9, and copies it
into the second mirrored left to right.

## Why GGGCode

**Kept from G-Code:** one command per line, a command code made of a letter and
a number, arguments that each start with a letter, and `;` comments. That makes
it easy to stream, easy to parse one character at a time, and readable in a log.

**Changed:**

- A value can be a list, a range, a multi-axis coordinate, a hex-encoded list,
  a named constant, a string, or a reference into a buffer, not just a decimal.
- Behaviour comes from command sets you load, not from a fixed command table.
- A machine can describe its own commands, arguments and enums as GGG records
  (`D1`), so a client can discover what a device supports.

## Status

GGGCode is at version 0.7.0. Until 1.0, command codes and syntax can change in a
minor release; breaking changes are listed in the
[changelog](CHANGELOG.md).

## Documentation

| Doc | What it is |
| --- | --- |
| [docs/tour.md](docs/tour.md) | **Start here.** A guided walk through the language, numbers → ranges → references → matrices → blit → flow. |
| [docs/cases.md](docs/cases.md) | The living reference: every feature as a runnable, visualized, test-backed example (generated from `cases/*.yaml`). |
| [docs/commands.md](docs/commands.md) | Per-command reference: what each argument letter means, responses, and example links (generated from the command definitions). |
| [docs/glossary.md](docs/glossary.md) | Definitions for language concepts, argument codes, and the TypeScript API. |
| [docs/runtime.md](docs/runtime.md) | How the runtime executes: machine, parse pipeline, hooks, `Solve`, matrix registers. |
| [docs/protocol.md](docs/protocol.md) | How `D1`, `D2`, `D4`, `D5`, and `D6` describe the language as GGG records. |
| [docs/cxx.md](docs/cxx.md) | C++17 setup, numeric traits, compile-time feature gates, and embedded size notes. |

## Install and run

GGGCode needs Node.js 18.3 or newer, the first release with `util.parseArgs`,
which the CLI uses. Node 18 is past end of life, so prefer Node 20 or newer.

The `gggcode` package installs a command named `ggg`:

```bash
npm install -g gggcode
```

Or add the library to an application:

```bash
npm install gggcode
```

The CLI loads no command sets unless asked. `--all` (`-a`) loads all of them;
`--extension` (`-x`) loads one by its full name or short name (`p`, `g`, `t`,
or `d`):

```bash
ggg -a program.ggg
ggg -x p numbers.ggg
ggg -x g image.gggx
```

### Image output

With the graphics set (`ggggx`) loaded, `--output` (`-o`) writes the buffer
from each `G13` display command as a PNG. Use `%d` for a zero-based frame
number, or `%04d` to zero-pad it:

```bash
ggg -a --output frame-%04d.png animation.gggx
# frame-0000.png, frame-0001.png, ...
```

A path without a frame marker, such as `--output latest.png`, is overwritten
on each `G13`, so it always holds the most recent frame.

## Basic syntax

```text
Command Arguments ; Comment
```

A command is a letter followed by a whole number (`P10`, `G40`). Each argument
after it is one code letter followed by its data (`V1,2,3`, `R"img"`). Comments
run from `;` to the end of the line.

What an argument letter means depends on the command; the
[command reference](docs/commands.md) lists every argument of every command.
These letters recur across commands:

| Letter | Usual meaning | Example |
| --- | --- | --- |
| `V` | Values | `P10 V1,2,3` |
| `R` | The register (buffer or procedure) the command works on | `G10 R"img"` |
| `W` | The destination buffer of a copy (`G40`, `G41`) | `W"dest"` |
| `L` | The name to give something being created | `G30 L"img"` |
| `S` | Size, or dimensions for a new buffer | `G30 S1,8,8` |
| `P` | Position (offset) in a buffer | `G20 P0` |
| `T` | Type or mode, such as a storage type or transform | `T"box"` |
| `M` | Coefficients, or the kernel buffer for `G41` | `M2.5,-0.5,0,3` |
| `F`, `E`, `Q` | Filter, edge mode, and combine operator | `F1` |

Buffer dimensions and positions list the component axis first, then X, Y and Z,
so `S1,8,8` is an 8×8 buffer with one component per cell, and `S3,8,8` holds
three (say red, green and blue).

In the examples below, the name in parentheses after a result, such as
`(range_incl)`, is the [case](docs/cases.md) that tests it.

## First programs

Print some numbers, then a range, then a range divided into points. These
examples run in the test suite.

```ggg
P10 V1,2,3        ; -> 1,2,3      (print_list)
P10 V1:5          ; -> 1,2,3,4,5  (range_incl, inclusive range)
P10 V0:10/5       ; -> 0,2.5,5,7.5,10  (range_count, range divided into 5 points)
```

Write into a buffer and read it back:

```ggg
G30 R0 L"numbers" S3
G20 R0 P0 V7,8,9  ; write 7,8,9 at offset 0 of register 0
G10 R0 P0 S3      ; -> 7,8,9      (matrix_write_read)
```

See the [tour](docs/tour.md) for the full progression, with diagrams.

## Arguments

- **Numbers**
  - Decimal: `123`, `-45.67`, `1.23e-4`
  - Hex integer: `0X1F` → `31`. Any width, read as one number (`0X100` → `256`).
  - **Hex lists**: everything after the prefix is split into fixed-width groups
    of hex digits, *one value per group*, so a single token carries a whole list
    of numbers. The prefix picks the group width and whether values are raw or
    normalized to 0..1:

    | prefix | digits per value | value range | example |
    | --- | --- | --- | --- |
    | `0I` | 1 | `0`–`15` | `0I5A` → `5, 10` |
    | `0G` | 2 | `0`–`255` | `0G5A3B` → `90, 59` |
    | `0J` | 1 | `0`–`1` (*n*/15) | `0J8` → `0.5333` |
    | `0H` | 2 | `0`–`1` (*n*/255) | `0H80` → `0.5020` |

    So `0I` and `0G` decode raw integers, while `0J` and `0H` divide by the widest
    value the group can hold: `0JF` and `0HFF` are both exactly `1`. The list is
    as long as you make it: `0IFF00` → `15, 15, 0, 0`.
  - Prefixes and digits are case-insensitive (`0x1f`, `0i5a`). A leading sign
    negates every value the token carries: `-0X1F` is `-31` and `-0I5A` is
    `-5, -10`.
- **Strings**
  - Quoted: `"Hello, world!"`
  - To end of line: `` `Rest of line becomes string``. It takes everything to
    the end of the line, including any `;`, so it cannot be followed by a
    comment.
  - From a [text buffer](docs/runtime.md#text-buffers): `$names[0]` stands for
    the text in that cell.
- **Unitary constants**: named numeric literals (ASCII forms case-insensitive):
  `K`=1, `Z`=0, `N`=−1, `π`=3.14159…, `τ`=2π, `φ`=1.61803… (golden ratio),
  `γ`=0.57721… (Euler–Mascheroni), `∞`=infinity, `∅`=not a number (what 0/0
  gives). A leading sign negates one: `-π` is −3.14159, `-N` is 1. Infinity and
  NaN print as `∞` and `∅` too, so output holding them reads back. A range with
  `∅` in it is a single `∅`, and as an index it names no cell.
- **Unicode characters**: every *other* non-ASCII character is a numeric literal
  for its Unicode code point, and lists like any other value:

  ```ggg
  P10 V☃            ; -> 9731
  P10 V你            ; -> 20320
  P10 V€            ; -> 8364
  P10 V😀            ; -> 128512      (astral plane: the full code point)
  P10 V☃,你          ; -> 9731,20320
  ```

  The constants above are the only exception, and they are otherwise unremarkable
  letters: `α` is `945` and `β` is `946`, but `γ` is a named constant, so it
  gives `0.5772…` rather than `947`. A sign negates a code point too: `-☃` is
  `-9731`.
- **References** into named buffers: `$name`, indexed `$name[1]`, ranged `$name[0:2]`, multi-axis `$name[a|b]`, or offsets `$name@[...]`.
  A reference can stand in for any number, inside a subscript or out: `$name[$i[0]]`,
  `$m[0|$x|$y]`, `V0:$n`. One that yields several values gives one index, range or
  coordinate per value.
- **Registers** are selected by `R` — `R0` by index or `R"img"` by name — for
  matrix buffers and procedure bodies alike. A command that copies between
  buffers (`G40`, `G41`) selects its destination with `W` in the same way. `L`
  never selects; it only assigns a name where one is created or edited (`G30`,
  `T10`). See [register addressing](docs/glossary.md#register-addressing).

### Ranges

- **Inclusive / exclusive**: `1:10` (includes 10), `1>10` (stops before 10)
- **Open-ended**: `1:` or `1>`. An omitted end runs to the dimension of the
  matrix the range is resolved against, so it sweeps to the end of that buffer.
  The two spellings differ only in whether the endpoint itself is included, which
  lands on the same values:

  ```ggg
  G30 L"q" S5
  G20 R"q" V10,20,30,40,50
  P10 V$q[1:]       ; -> 20,30,40,50   (index 1 through the last element)
  P10 V$q[1>]       ; -> 20,30,40,50
  P10 V$q[0:]       ; -> 10,20,30,40,50
  ```

  An open range needs a dimension to run to. In a plain value context there is no
  matrix, so it has no extent and stays a single point:

  ```ggg
  P10 V1:           ; -> 1
  ```

  In a multi-axis subscript each axis is a coordinate measured against the
  matrix's own dimensions, so `$m[x|y]` reads the cell at (x, y), `$m[0:|y]` is
  row y, and a coordinate past an axis gives no values (and no error).
  `$m@[x|y]` gives the flat offset of the same cells instead of their values.
- **Count**: `1:10/4` (range divided into 4 points)
- **Step**: `0:10:2`
- **Multiplier**: `5*3` multiplies, and applies to every value of a range.
- **Multi-axis**: `1|2|3` (axes combined coordinate-wise)
- **Lists**: `1,2,3`

A range has four parts: start, end, step and multiplier. `:` fills them in that
order, so `10:30:4:3` is start 10, end 30, step 4, multiplier 3. `/` sets the
count, `>` sets an exclusive end, and `*` sets the multiplier directly, so parts
can be skipped: `2*10` is a multiplier with no range.

```ggg
P10 V5*3          ; -> 15
P10 V0:4*2        ; -> 0,2,4,6,8
P10 V10:30:4:3    ; -> 30,42,54,66,78,90
```

Any part can be a reference, read when the range is expanded:

```ggg
G30 L"n" S1
G20 R"n" V3
P10 V0:$n         ; -> 0,1,2,3
P10 V0:9/$n       ; -> 0,4.5,9
```

## Command sets

The core language (`ts/ggg/`) is data + dispatch only; behaviour comes from
command sets. Each is named `ggg` + a one-letter short name + `x` (for
extension):

- **ggggx** (`g`): graphics / matrix buffers (init, read, write, blit, convolve)
- **gggpx** (`p`): print / processing
- **gggtx** (`t`): flow control (procedures, conditionals, iteration, labels and jumps, async export)
- **gggsx** (`s`): [streams](docs/gggsx.md) between a program and its host
- **gggax** (`a`): [text](docs/gggax.md) (join, split, pad, compare, read as a number)
- **gggdx** (`d`): the language describing itself (`D1` complete, `D2` basics, `D4` commands, `D5` enums, `D6` controls)

The `D` commands answer with ordinary GGG records, not comments, so a client
can learn a machine's commands, arguments, enums and UI controls by parsing its
output. See [docs/protocol.md](docs/protocol.md) for every record type.

TypeScript hosts can turn that output into linked lookup tables, where each
argument points at its domain and each domain at its values, with
`ParseLanguageDescription`. It accepts `D1` wire text or the tokens that
`Machine.run()` or `Runner` return:

```ts
import { KitchenSinkMachine, ParseLanguageDescription } from "gggcode"

const machine = new KitchenSinkMachine()
const language = ParseLanguageDescription( await machine.run( "D1" ) )
language.commands.G20.args.R.domain       // ggggx.register
language.records["D-60"]                  // emitted control schema
language.domains["ggggx.operator"].valuesByName.add
language.controls                         // parsed JSON control objects
```

The C++17 runtime can be assembled from the same command sets with
compile-time feature gates. See the [C++ guide](docs/cxx.md) for a compiling
example, numeric traits, all flags, and measured ESP32 size effects.

## Implementing custom commands

For a ready-to-run TypeScript host with every built-in command set installed,
use `KitchenSinkMachine`. It includes `gggpx`, `ggggx`, `gggtx`, `gggsx`,
`gggax`, and `gggdx`, the same machine the CLI builds with `--all`:

```typescript
import { KitchenSinkMachine } from "gggcode"

const machine = new KitchenSinkMachine()
await machine.run( 'G30 L"frame" S1,8,8' )
await machine.run( "D1" )
```

Constructor options are the normal `Machine` options. Additional `commands`
extend or override the kitchen-sink defaults.

To build your own, define a command set, create a `Machine`, and run code.
`run()` returns a promise of the output tokens. A command supplies hooks at the
points the parser reaches (`Command` → `Code` → `Value` → `End`):

```typescript
import { Machine, Hooks } from "gggcode"

const commands = {
  "P0": {
    description: "Print each value",
    [Hooks.Value]: ( { value } ) => console.log( value ),
  },
}

const machine = new Machine( { commands } )
await machine.run( "P0 V1,2,3" )
```

See [docs/runtime.md](docs/runtime.md) for the full hook lifecycle and execution model.

## Limits

- **Numbers**: TypeScript uses JavaScript doubles. The C++ number type is chosen
  at compile time (float, double or fixed-point; see [docs/cxx.md](docs/cxx.md)),
  so results agree with TypeScript within a small tolerance, not bit for bit.
  TypeScript reads whole numbers exactly up to 2⁵³ − 1 (9007199254740991),
  including any width of `0X` number; past that they round to the nearest
  double. The C++ runtime reads at most 7 digits of a `0X` number.
- **Values per line**: a line may produce 4194304 values in TypeScript and 65536
  in C++ (`maxValues`), across all its arguments. A longer one stops there and
  fails with
  `OK F9; too many values`. A subscript that names a great many cells
  (`$r[0:∞]`) counts too, even if none of them exist.
- **Work**: one line, with everything it sets running, may do a bounded amount
  of work (`maxWork`), then fails with `OK F9; too much work`. A host can also
  stop a program at any moment. See
  [docs/runtime.md](docs/runtime.md#the-work-limit).
- **Memory**: a host sets how many bytes a program may hold (`maxMemory`,
  `maxMatrixMemory`, `maxProcedureMemory`, `maxStreamMemory`), and can put a machine back to its
  starting state with `reset()`. Going over fails with `OK F9; out of memory`.
  See [docs/runtime.md](docs/runtime.md#memory-limits-and-reset).
- **Errors**: a command that fails answers with a failure status, such as
  `OK F1; Command not found` or `OK F5; Buffer not found.` Malformed values are
  dropped without an error: an unterminated string, for example, reads as
  nothing.

## Development

```bash
npm test                 # TypeScript conformance suite (jest)
npm run build:conformance # regenerate golden.json, cases.md, commands.md, C++ header
npm run build:docs        # regenerate docs/cases.md + docs/img/*.svg
npm run build:commands    # regenerate docs/commands.md
npm run check:codegen     # CI: verify all generated artifacts are fresh
```

The build scripts in `ts/cxx/*.script.ts` are TypeScript, run directly on Node
by the `tsx` devDependency.

Cases live in `cases/*.yaml`; each is at once a spec, a doc example, and a
cross-engine conformance test (for example, [cases/hex.yaml](cases/hex.yaml)).
Add or edit a case there and regenerate.

## License

ISC License. Contributions welcome: open an
[issue](https://github.com/koopero/GGGCode/issues) or pull request.

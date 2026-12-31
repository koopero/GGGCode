# A Tour of GGGCode

This is the guided path through the language. Every `ggg` program below is
executed by the documentation test suite. Links jump to the focused
[conformance cases](cases.md) for exact outputs and diagrams. For per-command
details, see the [command reference](commands.md); for how it all runs, see the
[runtime guide](runtime.md).

A GGGCode program is a sequence of lines. Each line is a **command** (a letter + number,
like `P10`) followed by space-separated **arguments**, each a code letter and its data.
We'll use `P10` — "print numbers" — to echo values so we can see them. Every
`ggg` block below is standalone and can be saved to a file and run with
`ggg -a file.ggg`.

```ggg
P10 V1,2,3        ; -> 1, 2, 3
```

The `V` (value) argument carries a comma list. → [print_list](cases.md#print_list)

---

## 1. Numbers and encodings

Values can be plain decimals (`123`, `-45.67`, `1.23e-4`), but GGGCode's reason for being
is its denser encodings.

**Unitary constants** are single-token numbers:

```ggg
P10 Vπ            ; -> 3.141592653589793
```
→ [unitary_pi](cases.md#unitary_pi). Also `K`=1, `Z`=0, `N`=−1, `τ`, `φ`, `γ`,
`∞` (infinity) and `∅` (not a number). The letter `e` belongs to scientific notation and is not a constant.

**Hex** comes in a family. Beyond the plain integer `0X1F`, the *normalized* forms map hex
digits onto the 0..1 range — ideal for pixel/colour data:

```ggg
P10 V0H80         ; -> 0.502   (two nibbles, 0x80/0xFF)
```
→ [hexnorm2_80](cases.md#hexnorm2_80). The reference renders these as brightness swatches,
so you can see the quantization steps. (`0J` is the 1-nibble, 16-step version; `0I`/`0G`
are fixed-width hex *lists*.)

`E` prints in one of these instead of decimal:

```ggg
P10 E"0H" V0,0.5,1  ; -> V0H007fff
```
→ [print_encoding](cases.md#print_encoding).

---

## 2. Ranges and sweeps

A range expands one argument into many values — the core of GGGCode's expressiveness.

```ggg
P10 V1:5          ; -> 1, 2, 3, 4, 5   (inclusive)
```
→ [range_incl](cases.md#range_incl). Use `>` for an exclusive end (`1>5` → 1,2,3,4).

Divide a span into a fixed number of points with `/`, or step it with `:step`:

```ggg
P10 V0:10/5       ; -> 0, 2.5, 5, 7.5, 10
```
→ [range_count](cases.md#range_count) (the reference draws this as dots on a number line).
And `0:10:2` → 0,2,4,6,8,10 → [range_step](cases.md#range_step).

The `|` operator builds **multi-axis** values that combine coordinate-wise:

```ggg
P10 V1|2|3        ; -> 6   (lone axes add: 1+2+3)
```
→ [multiaxis](cases.md#multiaxis). With ranges per axis, `|` produces the Cartesian sweep —
see [multiaxis_range](cases.md#multiaxis_range).

---

## 3. References

`$name` reads a named buffer (register). Create and populate `r`, then reference
all of it or a subscript:

```ggg
G30 L"r" S3
G20 R"r" V10,20,30
P10 V$r           ; -> 10, 20, 30   (whole buffer)
P10 V$r[1]        ; -> 20           (one index)
G30 L"i" S3
G20 R"i" V2,0,1
P10 V$r[$i[0]]    ; -> 30           (an index read from another buffer)
P10 V$r[$i]       ; -> 30, 10, 20   (one index per value)
```
→ [ref_bare](cases.md#ref_bare), [ref_subscript](cases.md#ref_subscript),
[ref_nested_index](cases.md#ref_nested_index). Subscripts take ranges and multi-axis too
(`$r[0:2]`, `$r[a|b]`), and `$name@[...]` yields flat *offsets* instead of values — see the
[references](cases.md#references) and [offset](cases.md#offset) tags. A reference can stand
anywhere a number can: inside a subscript as an index, a range end, step or count, or one axis
of a coordinate (`$m[0|$y]`, `$r[$a:$b]`); and in a plain value list as a range bound or axis
(`V0:$n` counts up to the value in `n`) — see [ref_range_end](cases.md#ref_range_end).

---

## 4. Matrix buffers

Buffers are the typed, multi-dimensional registers GGGCode reads and writes. `G20` writes,
`G10` reads back:

```ggg
G30 R0 L"numbers" S3
G20 R0 P0 V7,8,9  ; write 7,8,9 at offset 0 of register 0
G10 R0 P0 S3      ; -> 7, 8, 9
```
→ [matrix_write_read](cases.md#matrix_write_read). `R` selects the register, `P` the offset,
`S` the size to read. Both are per-axis lists, component first: on a 2-D buffer
`P1,2 S1,3` reads a box one component wide and three cells long.

A `Q` operator combines instead of overwriting:

```ggg
G30 L"values" S3
G20 R"values" V10,20,30
G20 R"values" P0 Q"add" V5,5,5
G10 R"values" P0 S3       ; -> 15, 25, 35
```
→ [op_add](cases.md#op_add). Also `sub`, `mult`, `min`, `max`, `neg`, `sqrt`
([operator](cases.md#operator)).

`G` repeats the values until the box is full. G20 writes values as they arrive, so `G`
must come before `V`. Values that come before it are written once:

```ggg
G30 L"row" S3
G20 R"row" GK V5   ; -> 5, 5, 5
G20 R"row" V7 GK   ; -> 7, 5, 5: G came too late
```
→ [matrix_write_repeat_fill](cases.md#matrix_write_repeat_fill),
[matrix_write_repeat_after_value](cases.md#matrix_write_repeat_after_value). `G30` keeps its
values until the end, so there `G` may come before or after `V`.

A buffer can hold text instead of numbers, one text of any length to a cell. A reference to
a cell then stands for its text, here the name of the buffer to read:

```ggg
G30 L"names" T"Text" V"left","right"
G30 L"right" V7,8
G10 R$names[1]    ; -> 7, 8
```
→ [text_create](cases.md#text_create), [text_selects](cases.md#text_selects).

`P13` prints text and numbers together, as a comment:

```ggg
G30 L"label" T"Text" V"Lamp","Fan"
G30 L"on" V1,0
P13 A$label[0],": ",$on[0]    ; answers ;Lamp: 1
```
→ [print_text_from_buffers](cases.md#print_text_from_buffers). See
[Text buffers](runtime.md#text-buffers).

`A` commands make new text, take it apart and compare it. Here a typed line is split into
words, and the last one is read as a number:

```ggg
G30 L"word" T"Text" S3
G30 L"n"
G30 L"line" T"Text"
A41 W"word" V"set lamp 5"
A47 W"n" V$word[2]
A40 W"line" V$word[1]," is at ",$n[0] D1    ; -> "lamp is at 5.0"
```
→ [split_words](cases.md#split_words), [number_read](cases.md#number_read),
[join_line](cases.md#join_line). See [gggax](gggax.md).

---

## 5. Blit — transform-copy

`G40` copies one buffer into another through a spatial transform: scale, flip, rotate,
transpose, with sampling filters and edge modes. This is where the visual reference earns
its keep. Each example below creates a 3×3 source grid `1..9` and a zeroed destination.

A **box** transform selects a source rectangle and stretches it to fill the destination.
Running its range backwards flips an axis:

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G40 R"source" W"dest" T"box" M2.5,-0.5,0,3 F1
G10 R"dest" ; -> 3,2,1, 6,5,4, 9,8,7
```

![blit_box_flip_x](img/blit_box_flip_x.svg)

→ [blit_box_flip_x](cases.md#blit_box_flip_x). The shared colours make the mirror obvious.

A **map** transform points each destination axis at a source axis — swap them to transpose:

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G40 R"source" W"dest" T"map" M1,0,3,0,0,3 F1
G10 R"dest" ; -> 1,4,7, 2,5,8, 3,6,9
```

![blit_map_transpose](img/blit_map_transpose.svg)

→ [blit_map_transpose](cases.md#blit_map_transpose). The full set — magnify/minify,
rotate, filters (`F`), edges (`E`), and write operators (`Q`) — is under the
[blit](cases.md#blit) tag.

An **offset** performs a one-to-one source lookup in pixel coordinates, which is
particularly useful for neighbourhood and stencil operations:

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G40 R"source" W"dest" T"offset" M-1,0 F1 E3
G10 R"dest" ; -> 0,1,2, 0,4,5, 0,7,8
```

Unlike a box, offset mode never stretches when the source and destination sizes
differ. Missing `M` axes default to zero, while the usual filter (`F`) and edge
(`E`) rules still apply.

### Convolve — kernels

`G41` slides a **kernel** over a buffer and writes one value per destination cell. The
kernel is an ordinary buffer named by `M`, and its dimensions are the kernel size. Here a
normalized 3×3 box blur uses the zero edge (`E3`), where taps outside the source take no
part. The border renormalizes, so a linear ramp comes through unchanged:

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G30 L"kernel" S3,3
G20 R"kernel" GK V1
G41 R"source" W"dest" M"kernel" T"normalized" E3
G10 R"dest" ; -> 3,3.5,4, 4.5,5,5.5, 6,6.5,7
```

![convolve_normalized_zero_edge](img/convolve_normalized_zero_edge.svg)

→ [convolve_normalized_zero_edge](cases.md#convolve_normalized_zero_edge). `T` picks the
mode: `add` (the default weighted sum), `normalized`, `min` or `max`. Every mode weights
each tap and skips zero weights, so a 0/1 kernel works as a shape mask, and `min`/`max`
with one give erosion and dilation. `V` moves the kernel's anchor away from its centre.

A kernel with fewer axes than the source runs along the axes it has, so two 1-D passes
make a separable filter. It is correlation: the kernel is not flipped, so an asymmetric
kernel reads the way it is written:

```ggg
G30 L"source" S3,3
G30 L"dest" S3,3
G20 R"source" V1:9
G30 L"kernel" S3
G20 R"kernel" V-1,0,1
G41 R"source" W"dest" M"kernel" E1
G10 R"dest" ; -> 1,2,1, 1,2,1, 1,2,1
```

→ [convolve_is_correlation](cases.md#convolve_is_correlation). The destination must
differ from the source and the kernel. The rest of the modes and edges are under the
[convolve](cases.md#convolve) tag.

---

## 6. Flow control

The `gggtx` subsystem adds blocks closed by `T0`.

A **conditional** (`T9`) runs its block once when a condition holds — `A` = all values
truthy, `Y` = any. Every number but 0 is truthy, and every text but the empty one:

```ggg
T9 A1
P10 V42
T0                ; -> 42  (A1 is truthy, so the block runs)
```
→ [cond_all_true](cases.md#cond_all_true).

**Iteration** (`T9 V…`) runs the body once per value, exposing it through a register:

```ggg
T9 V5 R"it"
P10 V$it
T0                ; -> 5
```
→ [iter_single](cases.md#iter_single).

`P` selects a flat scalar offset within an iteration register:

```ggg
G30 L"r" S3
G20 R"r" V10,20,30
T9 V5,6 R"r" P1
  P10 V$r
T0                ; -> 10,5,30 then 10,6,30
```

**Procedures** capture a body with `T10` and replay it with `T11`:

```ggg
T10 L"p"
  P10 V42
T0
T11 R"p"          ; -> 42
```
→ [flow_define_run](cases.md#flow_define_run).

**Labels and jumps** work inside a block. `T20` marks a place and `T21` jumps to it,
forward or back:

```ggg
T9 A1
  T21 R"skip"
  P10 V1
  T20 L"skip"
  P10 V2
T0                ; -> 2
```
→ [jump_in_conditional_block](cases.md#jump_in_conditional_block).

`T21` takes the same `A`/`Y`/`N` conditions as `T9`, so a conditional jump back is a loop:

```ggg
G30 L"n" S2
T10 L"count"
  T20 L"top"
  P10 V$n[0]
  G20 R"n" P0 Q"add" V1
  G20 R"n" P1 V$n[0]
  G20 R"n" P1 Q"lt" V3
  T21 R"top" A$n[1]
T0
T11 R"count"      ; -> 0, 1, 2
```
→ [jump_back_loop](cases.md#jump_back_loop).

A block here means a procedure run, the half of a conditional that ran, or one pass of
an iteration. The rules:

- **Only inside a block.** At the top level `T20` and `T21` fail: the program as it
  streams in keeps no lines to jump back to.
- **Only the block's own labels.** A label inside a nested block can't be a target,
  so a jump never lands inside a block. If the label isn't found, `T21` fails with `F10`.
- **The first matching label wins**, and with no condition `T21` always jumps.
- **Loops are bounded.** Every line a loop runs counts against the machine's work
  budget, so an endless loop stops with `F2`. See the
  [runtime guide](runtime.md#blocks-labels-and-jumps).

More under the [flow](cases.md#flow) tag.

---

## Where to next

- Browse every feature with diagrams in the [cases reference](cases.md).
- Look up a command's arguments in the [command reference](commands.md).
- Understand the machine, parser, and hooks in the [runtime guide](runtime.md).

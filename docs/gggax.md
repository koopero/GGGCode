# gggax — text

[Text buffers](runtime.md#text-buffers) and [streams of text](gggsx.md#streams-of-text) hold
text. The seven `A` commands make new text, take it apart, and compare it:

```ggg
G30 L"temp" V21.4583,7
G30 L"lcd" T"Text" S2
A40 W"lcd" V"Temp ",$temp[0],"°C" D1
G10 R"lcd"        ; -> "Temp 21.5°C",""
```

`G` commands keep to numbers and their axes. Text has a family of its own, and `Text` is
still a storage like any other, so `G30` and `S30` are what make the buffers and streams.

## The commands

**`V` goes in, `W` is the buffer the answers go to, and `P` is the first place there.** `A40`
to `A42` need a text buffer in `W`, and `A45` to `A48` one of numbers.

| command | does | example | gives |
| --- | --- | --- | --- |
| [`A40`](commands.md#a40) join | many values into one text | `V"Temp ",$t[0],"°C" D1` | `Temp 21.5°C` |
| [`A41`](commands.md#a41) split | one text into many | `V"set lamp 5"` | `set`, `lamp`, `5` |
| [`A42`](commands.md#a42) fit | cuts or pads each text to a size | `V7 S2 T"right" B"0"` | `07` |
| [`A45`](commands.md#a45) is | 1 if a text is one of those in `B`, else 0 | `V"fan" B"lamp","fan"` | `1` |
| [`A46`](commands.md#a46) which | the place in `B` of the same text | `V"fan" B"lamp","fan"` | `1` |
| [`A47`](commands.md#a47) number | reads each text as a number | `V"40","x" N-1` | `40`, `-1` |
| [`A48`](commands.md#a48) length | characters in each text | `V"né"` | `2` |

| letter | means |
| --- | --- |
| `B` | the other text: what goes between, what to split at, what to pad with, or what to compare with |
| `D` | decimals, 0 to 16, for any number that becomes text; without it, as `P13` prints it |
| `S`, `X` | in `A42`, how many characters, and which one to start from |
| `T` | in `A42`, which side the text sits on: `left`, `right` or `center`. Without it, nothing is padded |
| `N` | in `A46` and `A47`, the answer when there is none |
| `H` | in `A41`, a buffer for the number of pieces, as on `S25` |

The rules below have runnable cases under
[text commands](cases.md#text-commands).

## What they make possible

**A 16-character display:**

```ggg
G30 L"temp" V21.4583
G30 L"on" V1
G30 L"state" T"Text" V"off","on"
G30 L"lcd" T"Text" S2
A40 W"lcd" P0 V"Temp ",$temp[0],"°C" D1
A40 W"lcd" P1 V"Lamp ",$state[$on[0]]
A42 W"lcd" V$lcd S16 T"left"
```

**A clock:**

```ggg
G30 L"time" V7,5
G30 L"d" T"Text" S2
G30 L"clock" T"Text" S1
A42 W"d" V$time S2 T"right" B"0"       ; "07", "05"
A40 W"clock" V$d B":"                  ; "07:05"
```

**Obeying a typed line.** `set lamp 5` runs the procedure `set`. A verb with no procedure
fails with `F6`, and a name that isn't in the list writes nothing:

```ggg
G30 L"names" T"Text" V"fan","lamp"
G30 L"level" S2
G30 L"word" T"Text" S3
G30 L"at"
G30 L"n"

T10 L"set"
G20 R"level" P$at[0] V$n[0]
T0

A41 W"word" V"set lamp 5"
A46 W"at" V$word[1] B$names
A47 W"n" V$word[2] N100
T11 R$word[0]
G10 R"level"      ; -> 0, 5
```

**CSV.** `A40` writes a row, and `A41` reads one, keeping empty fields:

```ggg
G30 L"row" T"Text"
G30 L"f" T"Text" S4
A40 W"row" V21.4583,7,0.5 B"," D1      ; "21.5,7.0,0.5"
A41 W"f" V"a,,c" B","                  ; "a", "", "c", ""
```

**Replacing.** Split at the old text, then join with the new one:

```ggg
G30 L"part" T"Text" S8
G30 L"n"
G30 L"out" T"Text"
A41 W"part" V"a-b-c" B"-" H"n"
A40 W"out" V$part[0>$n[0]] B"_"        ; "a_b_c"
```

## Rules

**Answers**

- **All or nothing.** Every answer is worked out before any is written, so `W` can also be
  read in `V`. A text over the buffer's longest length, or too much for the memory limit,
  fails and changes nothing.
- **`P` is a coordinate, as for `G20`.** Answers go on from there to the end of every axis,
  and any past the last place are passed over. `P`, `S` and `X` below 0 count as 0.
- **A number is fine where text is wanted**, in `V` and in `B`, so `B0` pads with zeros. The
  other way round takes `A47`.
- Where one text is wanted in `B`, the last one given counts.

**`A40` join**

- Without `B` it follows `P13`: text joins what is next to it, and two numbers in a row get a
  comma. With `B`, that goes between every two values.

**`A41` split**

- Without `B` it splits at runs of spaces, tabs and line breaks. With `B` it splits at each
  one, found from the left, and `B""` gives single characters.
- It never drops text: the last place takes whatever is left, unsplit. Places it doesn't need
  become `""`, so a loop can stop at the first empty one.
- `H` is how many pieces were written. An empty text has none, or a single empty one if `B`
  is a separator.
- Several values in `V` are joined first, as `A40` without `B` joins them.

**`A42` fit**

- A longer `B` repeats, starts over on each side, and is cut to what is missing. In the
  center, an odd one goes after the text.

**`A45` is and `A46` which**

- Text that differs only in case is different.
- `A46` without `N` answers −1, and a reference to place −1 yields nothing. A `Uint8` buffer
  turns −1 into 0, so give `N255` there.

**`A47` number**

- It reads decimals, such as `-0.5` and `2e3`, and `∞`, with any spaces, tabs or line breaks
  around them. Names the language gives numbers, such as `K` and `π`, and hex are texts like
  any other here.
- Without `N` it answers `∅` for anything else. C++ fixed-point builds have no `∅` and store
  0, so give an `N` there to tell the two apart.

**Decimals and characters**

- `D` rounds halves away from zero, from the value as it is stored, and never writes `-0`. A
  fixed-point build prints 21.4583 as `21.4582977294921875` without it.
- A character is one Unicode code point, so some emoji count as several.
- **Lengths don't count the same thing.** `S16` is 16 characters, but `Text(16)` is 16 bytes,
  and `°` takes two. A padded display line needs plain `Text`, or a higher limit.
- [Work](runtime.md#the-work-limit) counts the characters looked at, including every
  comparison `A46` makes.

## Leaving it out

A C++ build with [`GGGAX_ENABLE=0`](cxx.md#runtime-composition) has none of these commands,
and none of the buffers and streams that hold text.

## Left out for now

- **Upper and lower case.** Beyond A to Z it needs tables a small device can't spare, and
  `ß` becomes two letters.
- **Text to character codes and back.** A fixed-point number stops at 32767, so an emoji's
  code doesn't fit.
- **Sorting** and **patterns.**

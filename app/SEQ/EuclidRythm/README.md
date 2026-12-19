# SEQ/EuclidRythm

<img align="right" src="EuclidRythm.png" width=256px />

Four Euclidean rhythms in time with the clock on two pages (T1 and T2 on page 1, T3 and T4 on page 2), each spreading
its hits as evenly as possible over its steps, plus T1 OR T2 and T1 AND T2. Different lengths give polyrhythms.

```
#LEN 8,  #HIT 3            x..x..x.
#LEN 8,  #HIT 5            x.xx.xx.
#LEN 16, #HIT 4            x...x...x...x...
#LEN 8,  #HIT 3, #ROT 1    .x..x..x
```

## Parameters

| Knob | Range | Default | |
|---|---|---|---|
| #LEN (T1 ... T4) | 0 ... 20 | 16 | steps. 0 silences the rhythm |
| #HIT (T1 ... T4) | 0 ... 16 | 4 | hits |
| #ROT (T1 ... T4) | 0 ... 32 | 0 | rotation in steps, modulo #LEN |

Page 1: left encoder edits T1's #LEN, #HIT, #ROT; right encoder edits T2. Page 2: left encoder edits T3, right encoder
edits T4.

Each rhythm of the current page is drawn as a circle, first step at the top, clockwise: dot = hit, square = rotated
start, small frame = current step. The shape in the middle shows the output (`T1`/`T2` on page 1, `T3`/`T4` on page 2)
and lights up (inverted) on a hit. The top centre shows the clock's step counter. The screensaver shows all four
rhythms at once, smaller: T1 and T3 in the top row, T2 and T4 in the bottom row.

## Inputs and outputs

- CLOCK-SOURCE: `CLK` (internal, T1 or MIDI) or a trigger input with one pulse per step. One step per 16th.
- RESET-TRIG: all four rhythms restart. MIDI notes on the track's channel with velocity > 100 and a clock restart reset
  too (not the notes of another track, `$<n>MIDI`).
- Outputs (I/O page), all 5 V / 10 ms triggers:

| Output | Trigger on |
|---|---|
| TRIG1-OUT | hits of T1 |
| TRIG2-OUT | hits of T2 |
| TRIG3-OUT | hits of T3 |
| TRIG4-OUT | hits of T4 |
| TRIG12-OR-OUT | hits of T1 or T2 |
| TRIG12-AND-OUT | T1 and T2 on the same step |

Before the release of 2026-12-08 the outputs 3 and 4 were T1 OR T2 and T1 AND T2 (TRIGS-OR, TRIGS-AND): a patch of
an older release plays TRIG3 and TRIG4 there, route TRIG12-OR and TRIG12-AND on the I/O page again. As virtual
signals the outputs are `$<track>A` ... `F` in the order of the table.

## How it works

Bjorklund's algorithm from [lib/misc/euclidean.h](../../../lib/misc/euclidean.h) (the header links Toussaint's paper
on Euclidean rhythms). Integer math only, so it would also run on a Teensy 3.2.

## Notes

- The step position is 8 bit, so all four rhythms restart every 256 steps. With a length that doesn't divide 256 one
  step plays out of turn there (#LEN 3, #HIT 1 hits on step 255 and again on 256).

Code 5.1 KB, RAM 692 bytes.

## License and credits

- `EuclidRythm.cpp`: © 2021 E.Heidt, MIT license (see [License](../../../README.md#license)).
- helpers in `../../../lib/misc`: Biquad by Nigel Redmon (EarLevel Engineering), biquad.hpp by KORG (BSD 3-Clause), others see the headers.

# DRUMS/Breaks

<img align="right" src="Breaks.png" width=256px />

Drum loops in time with the clock: a 16th of the clock is a 16th of the loop. The loops are flash blobs in the `!LOOP`
format (made by `break_pack.py` from a WAV, 10 ... 25 KB a loop); the parameter Loop picks one of them.

## Parameters

| Page | Parameter | Range | Default | |
|---|---|---|---|---|
| 1 | Pitch | V_OCT, -2 ... +2 octaves | C4: 0 V | the loop's pitch, 0 V (the knob at C4) its own; with the V/OCT input |
| 1 | Loop | the loops in the flash, by name | Amen | the loop played (below); without the Amen the first |
| 1 | Var | 0 ... 100 % | 0 % | the probability that a step plays another 16th than its own, a hit |
| 1 | Repeat | 0 ... 100 % | 0 % | the probability that the next steps play those before again (Rep.Len), from a hit |
| 2 | Mode | Beats, Slice, Tape | Beats | how the loop follows the clock (below) |
| 2 | Rep.Len | Rnd, 1/4, 1/8, 1/16, 1/32 | Rnd | what Repeat repeats, a choice (no knob): each time one of them, 4, 2 or 1 steps, half a step twice |
| 2 | Comb | 0 ... 100 % | 0 % | the feedback of a stereo ping-pong a 32nd of a beat long after the loop: a metallic ring in time ([Comb](#comb)) |
| 2 | Rep.Pit | -12 ... +12 semitones | 0 | each repeat in a row that many semitones higher (lower) than the one before |

The loop plays whole, from its first 16th (no Start and Length since 2026-12-06). Three triggers, BD, SD and HH (I/O
page: TRIG-INPUT(BD), (SD), (HH); MIDI notes 36, 38, 42), set where it plays (below: [Triggers](#triggers)).

<img align="right" src="Breaks_page2.png" width=256px />

- **Pitch**: in Beats and Slice the speed each 16th plays at, 0 V the loop's own speed and pitch at any tempo of the
  clock; +1 V an octave up. The V/OCT input (the I/O page, its quantizer and TRANSPOSE) adds to it; a new pitch from the
  next step on (MIDI notes play the triggers, the firmware gives a kit's Pitch no note). In Tape the tempo sets the
  speed and the pitch: Pitch is not used there.
- **Loop**: the loops the app finds when it is loaded, by name: its own (`DRUMS/<name>.loop`) and the user's
  (`<name>.loop`, no folder). Another loop plays from the next step on, from its start. A patch keeps the loop by its
  name too, so it finds it when loops came or went.
- **Var**: at each step, with this probability, another 16th of the loop instead of the step's own, one with a hit
  (below: one without would be a gap): one at the same place in the beat (4 16ths apart: a hit on the beat for one on
  the beat, an offbeat 16th for an offbeat one), so the groove stays; any other where the loop has none at that
  place. The one drawn or the next of them with a hit; none of them with one: the step's own. 0 % the
  loop as it is, 100 % a new 16th at every step that has one to choose. In Tape a jump with a crossfade of 1 ms, and
  back with the next step.
- **Repeat**: at the start of each group of Rep.Len steps (1/16: each step, 1/8: every 2nd, 1/4: every 4th, from the
  loop's position: a trigger's too), with this probability, the group plays the 16ths of the group before again (Var's
  choices too): 1/16 rolls and stutters, 1/4 a beat repeated. 1/32: the step plays the first half of the 16th before
  twice, the second time from the middle of the step on (a roll of 32nds). Rnd (the default): at each step one of
  the four that may begin there, at random (1/4 only at a beat's start, 1/8 at every 2nd step; with the Amen at 50 %
  they came 130, 120, 88 and 50 times in 1024 steps, 1/32 first). 0 % none, 100 % the same group on and on. Only a group
  that begins with a hit: one without (the tail of the hit before, silence) repeated would begin with a gap, after it
  the loop plays on (at 100 % until a group that begins with one, which is held). The steps go on counting under it, so
  the loop goes on at its place when Repeat comes down. Not at a reset (the loop at its start) nor before the steps
  after it or after another loop came make a group. Repeat comes before Var: a step repeated is not varied. In Tape each
  repeat jumps back with a crossfade of 1 ms.
- **Rep.Pit**: a repeat plays its 16ths this many semitones higher (lower, negative) than the 16ths themselves, the
  second in a row twice that, and so on: a roll that rises or falls (+1 at 1/16 a chromatic run up). A group (1/8,
  1/4) at one pitch; with 1/32 the step's second half one more. Back to 0 with a step that is not a repeat, a reset, a
  trigger, another loop. With Pitch at most 2 octaves either way (the interpolation reads at most 4 times the stored
  rate): at 100 % and +1 the roll climbs 24 semitones and stays there. In Tape the repeat's speed (the tempo's) times
  it. 0 changes nothing.
- **The hits**: the player tells a stored 16th with an attack from what the blob has: the ADPCM scale of the first
  blocks (from the attack's lead to a quarter of the 16th) 6 dB over the highest of the 4 blocks before, or the level
  of the highs 6 dB over theirs (a hi-hat the band under 5 kHz does not show). Of the 32 loops' 932 16ths with samples
  stored before them, the 584 with an attack in the decoded band (8 dB over the blocks before) are all taken but one,
  4 of the 281 without one (under 5 dB) too; the Amen has 25 of 38, Think 12 of 16. A 16th when Repeat asks for it
  (about 25 blocks' bytes for the Amen), then kept: all of a loop when it came took a frame of 42 ... 51 % on the
  O_C T4.0, the bytes read from the flash.
- **Beats** (the default): each step plays its 16th at Pitch's speed, from its attack (below) to the next one's. A
  clock faster than the 16th at that speed cuts it with the next step (a crossfade of 1 ms); one slower (or a higher
  Pitch) lets it end before the next step, and its end is looped until then: one jump back by what is to fill (12 ...
  34 ms), a crossfade of 6 ms at equal power, a second one and each after 3 dB softer. No gaps, the hits on the steps,
  the loop at the clock's tempo in its own pitch (as Ableton's Beats, its transients looped forward).
- **The attacks**: a drummer's hit may begin a few ms before its 16th (the Amen's on the 8ths up to 5 ms, some
  10 ms): the end of the 16th before it. The packer finds them (up to 12 ms before a 16th) and stores where each 16th's
  attack begins; Beats and Slice start a 16th there and end the one before it there. Played on as recorded, at another
  tempo the first ms of the next hit came before the step, the rest with it: a flam (the Amen at 120 BPM: 14 of its 64
  16ths, 2026-12-06). Tape plays the loop as recorded.
- **Slice**: as Beats, but silent after the 16th (a fade of 1 ms) until the next step: the gaps and the chopped sound
  of jungle at 170 BPM.
- **Tape**: the loop at the tempo of the clock, as a record at another speed: its pitch goes with the tempo (the
  Amen at 120 BPM 2.4 semitones below the original, at 170 BPM 3.6 above). A phase lock keeps it on the steps; a
  tempo change jumps once with a crossfade of 1 ms.

RESET-TRIG on the I/O page restarts the loop at its start, as a sequencer's reset (a trigger's position gone). The tempo
is the mean of the last 8 steps' intervals; a reset's is not one, nor the next one when it is off the tempo (a reset
inside a step of the clock: its next step comes early), the clock's own tempo until the step after it. Both pages show
the loop in a strip under the knobs, a cursor where it plays and one where each trigger's 16th plays; Mode turned, the
strip says for 1.5 s what the mode does. Without clock steps for two 16ths the loop stops and the display says
`NO CLOCK` (not while a trigger's 16th plays); after loading, it begins at the next bar start of the clock. Without a
loop in the flash it says `NO LOOPS IN THE FLASH` and stays silent.

## Comb

FX/Delay after the loop (and the triggers) at Time t=1, Pan 0 (all left), D/W 1, Color 0.5 and Feedb g = Comb, in
stereo as Delay: a ping-pong of two lines T long, T a 32nd of the clock's beat (15.6 ms at 120 BPM, 11.1 ms at 170).
The right line gets g times the left one's output and twice the loop, the left one g times the right one's output;
left out the loop and the left line, right the loop and the right line: the echoes go right (after T), left (2 T),
right (3 T) ..., each g softer. Their mean is a comb filter, y(n) = x(n) + g y(n - T): a ring at 1 / T (64 Hz at
120 BPM) and its harmonics, in time with the clock, the metallic, flanged sound of a break through a short delay; the
two sides apart (7 dB at 30 %) a width. With Delay's Color filters at 0.5 on the loop into the right line (one-pole
lowpass at 20 kHz, highpass at 20 Hz). Checked in test_qemu: a model of it against FX/Delay with a sine (220 Hz,
Feedb 0.3): left 91 dB, right 81 dB under the signal; Breaks against the same model: 79 and 80 dB.

Two lines of 2048 samples (8 KB) for Delay's two of 1 s: T up to 42.7 ms (44 BPM; under it T stays there); without a
clock 1/128 s, as Delay's; T's changes smoothed as Delay's (a jump over 0.1 s at once). The lines int16 and clipped as
Delay's: at 100 % it rings on. It adds level (at 60 % about 3 dB), which the firmware's soft limit takes
(`ENGINE_MODE_SOFT_LIMIT`). Breaks is a stereo engine since 2026-12-07 (both sides the same at 0 %, the left bit for
bit as before).

## Triggers

BD, SD and HH, each a TRIG of its own on the I/O page (`-` by default) and a MIDI note (36, 38, 42: the drum kits'):

- **BD** jumps to the loop's first kick: its start in 30 of the 32 loops (Around: its 13th 16th, Swat, only hats: its
  8th), the break from its top. **SD** and **HH** to one of the loop's 16ths of their kind at random (the Amen: 12 SD,
  19 HH of its 64).
- **A trigger** plays a 16th of the loop of its kind, and sets the loop's position there: its 16th plays at once on the
  loop's voice (what played fades out in 1 ms), from its attack to the next attack in the recording (the 16th, and the
  one after it where the recording goes on into one without a hit), then a fade-out of 1 ms; no step starts the voice
  again while it plays, and after it the loop goes on from there with the clock (Var and Repeat too: a 1/16 Repeat rolls
  the trigger's 16th when it played one; in Tape the voice plays on into the loop where it is near the clock). A trigger
  in the second half of a step counts for the next one (a sequencer's trigger a little before the clock's step), one in
  the first half for the step playing.
- **One voice**, not polyphonic: a trigger cuts what plays, the loop or a trigger before it, as a step does; of several
  at once only the first plays (BD before SD before HH).
- **Without a clock** the loop does not play, and the triggers play the loop's hits as a drum kit.
- **No 16th of its kind** (Hotline has no SD, Rill no HH): the trigger does nothing. After a loop came, the player
  measures its 16ths first, a few blocks a frame (the Amen: about 45 ms); a trigger before that does nothing.
- **The kinds**: of each 16th with a hit, the first 40 ms from its attack decoded: its level and the share of it
  under 150 Hz. BD: within 9 dB of the loop's loudest hit with 15 % of lows, or half of the most a hit within 9 dB has
  (2 % at least: Rapper's Delight's kicks have 2 ... 4 %, its snares under 1 %); SD: within 12 dB; HH: quieter, under
  30 % lows (the hats of most loops are in the band under 5 kHz, quiet; with more lows: the tail of a kick, none). The
  32 loops' 960 16ths as played: 208 BD, 214 SD, 225 HH, 313 none; the Amen's first bar `B-B-S-HSHHB-S-HH` (kick,
  kick, snare, ...).

## Loops

32 loops, 10 ... 51 KB each, 704 KB together: the Amen, Think, Funky Drummer, Apache, Impeach the President, It's a
New Day and 26 more breaks. Which, from where and how they were packed: [loops/README.md](loops/README.md). The
screenshot shows the Amen.

The web app writes them onto a module one by one: Extras, [Breaks] (or DRUMS/Breaks in the emulator's list) plays
the app in the emulator with the loops of [yaxu/clean-breaks](https://github.com/yaxu/clean-breaks) listed under it (a
click on one puts Loop on it), checked those on the module; [Apply] fetches the WAVs of those checked from there,
packs them in the page (`web-app/js/breakpack.mjs`, `break_pack.py` in JavaScript: the same bytes as `loops/`, a
second or so each; `node app/DRUMS/Breaks/break_pack_test.mjs` compares them) and writes them as `<Name>.loop`
(`web-app/js/breaks.js`).

## The format

The loop is packed small enough for the flash of an O_C T4.0 (the Amen's 4 bars: 22 KB, as 16-bit PCM 614 KB):

- **Resampled** to a 16th of a multiple of 16 samples, about 11 kHz by default (the band to 5 kHz), and with
  `--warp` read later or earlier where the drummer drifts against an even grid of 16ths: the hits on the clock's 16ths.
- **The 16ths stored** that `--map` names for the steps: bars that play parts of other bars again (16ths of the source
  from 0, ranges, `@ms` a range read later). Where the next stored 16th does not go on in the recording, the 16th ends
  with a fade-out of 1 ms and the next one fades in.
- **Block ADPCM**: blocks of 16 samples, each a byte for its predictor (8, of 2nd or 4th order, fitted to the loop) and
  its scale (3 dB steps), and 16 codes of 2, 3 or 4 bits (`--bits 16`: raw PCM, a reference). The predictor's samples
  at the start of each stored 16th are in the blob: playback may begin at any 16th.
- **The highs as noise** (`--hf`): above the band the loop is the noise of cymbals and snare, its spectrum's shape the
  same all the time. Stored is only its level, 4 bits a block; the player makes white noise through a highpass at the
  band's edge and a lowpass fitted to the loop, times that level, both moving with the speed it plays at.
- **The level**: the packer makes the loop's peak, as the player plays it (decoded, interpolated, with the highs),
  -1 dBFS (`--peak`; `--gain` a fixed gain instead), so a loud source does not clip (ADPCM's error and the noise of the
  highs put up to 2.5 dB on a source at 0 dBFS) and a quiet one is as loud as the others. At another tempo the noise
  may still put 1 or 2 dB on it: the firmware limits the player's output softly (`ENGINE_MODE_SOFT_LIMIT`, unchanged
  up to 0.85).
- **The attacks** (version 2 of the blob): each stored 16th's lead, how many blocks before its start its attack
  begins (`attack_leads()`: the level of the highs a block, the first block over 6 dB above the level before and
  12 dB under the attack's loudest), and the predictor's samples there, where Beats and Slice decode it from.
- The blob's header (`loop_header` in `Breaks.cpp`): the rate, the samples a 16th, the steps, the format, the highs'
  filters, the offsets of the tables (the steps' map, the predictors, the display's peaks, the levels of the highs,
  the blocks, the leads) and the command that made it. A blob of version 1 (no leads) plays as well.

The player finds the loops by listing the flash's folders `SYSTEM/DRUMS` and `SYSTEM/` (`scan()`) and reads each where
it is (`machine::fs_read()`), without a copy. It decodes as it plays (each of its two voices its own stream, from the
start of any 16th, in its own loop) into a ring of the last 512 samples, where Beats' loop finds the 16th's end again
without decoding it once more, and interpolates with a windowed sinc of 16 taps at the nearest of 64 phases
(`break_kernel.h`). It is compiled for size (`#pragma GCC optimize("Os")`), its decoder once for each predictor order
and code size (6 of them, 1 KB: 10 % fewer instructions in its busiest frame).

## A loop of its own

1. A WAV of the loop that begins and ends on a bar line (16-bit, any rate, mono or stereo), its length in 16ths.
2. `python3 app/DRUMS/Breaks/break_pack.py <file>.wav --steps <16ths> --hf --out <Name>.loop --wav /tmp/check.wav`
   (the defaults: 11025 Hz, 3 bits, a predictor of 4th order, the peak at -1 dBFS; `--wav` the player's sound at the
   loop's own tempo, to listen to; a name of at most 9 characters). `--map` and `--warp` as for the Amen:
   `break_pack.py --help`.
3. Onto the module as a blob `<Name>.loop` (the web app, its MCP: `install_data`, `build_app` with `blobs` in the
   emulator), or into the repository: `app/DRUMS/Breaks/loops/<Name>.loop`, its row, source and command in
   [loops/README.md](loops/README.md), `bash app/build.sh` (`app/index.json` lists it under `"data"`, the blob
   `DRUMS/<Name>.loop`). No firmware image with the apps takes a loop (`make_firmware_full.py`, the web app's
   image, `app/upload.py`): they are recordings of others; a module gets them from the web app's Extras, [Breaks].

About 5 KB a second of the loop (11 kHz, 3 bits, highs): a bar at 100 BPM 12 KB. At most 64 loops are offered.
Over the web app's MCP 256 KB of loops a call at most (`build_app`, `emulator_run`: about 11 of them).

`break_pack.py --kernel app/DRUMS/Breaks/break_kernel.h` writes the interpolation (the same for all loops).

Code and tables 16.5 KB, RAM 15.2 KB (the list of the loops 1.5 KB; the voices' rings of 512 samples: the loop's two and
measure()'s one, 3 KB; Comb's two lines 8 KB, the right output 0.1 KB); CPU with the Amen at 120 BPM (test_qemu): Beats
3.3 % (at most 8.0 %), Slice 2.8 % (6.0 %), Tape 3.1 % (6.7 %); on an O_C T4.0 at 122 BPM (the loop read from the
flash): Beats 5.0 % (8.8 %), Slice 4.2 % (5.8 %), Tape 4.5 % (5.6 %), a loop switched to while it plays at most 10 %
(2026-12-06, before the triggers).

## License and credits

- `Breaks.cpp`, `break_pack.py`: © 2026 E.Heidt, MIT license (see [License](../../../README.md#license)).
- The loops: the recordings of [loops/README.md](loops/README.md), not part of the MIT license.

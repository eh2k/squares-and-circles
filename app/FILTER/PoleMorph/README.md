# FILTER/PoleMorph

<img align="right" src="PoleMorph.png" width=256px />

A morphing pole/zero filter in the spirit of the morphing filters of 1990s samplers: a cascade of six 2-pole/2-zero
sections (12 poles) whose poles and zeros glide between the frames of a model. Stereo, also as INSERT-FX of a track.

The parameters are numeric fields in the left and right columns, as in SEQ/EuclidRythm; between them the model's
name, the filter's response live (20 Hz ... 20 kHz, +15 ... -30 dB; ticks at 100 Hz, 1 kHz, 10 kHz and 0 dB), the
two frames Morph is between dotted, and below it where Morph is (a tick per frame).

## Parameters

| left encoder | | right encoder | |
|---|---|---|---|
| MIX | dry ... filtered | TYPE | the model (below), 00 ... 05 |
| FREQ | shifts all frequencies, -4 ... +4 octaves (064: none) | RESO | scales all resonances (Q x 1/4 ... x 4, 064: x 1) |
| DRV | input gain up to +24 dB into a soft saturation | MRPH | Morph: from the first frame to the last |

The fields of floats show 000 ... 127 of their range (a firmware of 2026-11-16 or later).

## Models

| model | frames |
|---|---|
| Vowels | A, E, I, O, U: three formants and a fixed fourth |
| LP>HP | 8-pole lowpass to highpass, through a notch that sweeps down |
| Phaser | six notches that sweep up and spread apart |
| Cross | two resonances crossing each other |
| Metal | a harmonic comb (220 Hz) to the inharmonic modes of a bar |
| Pk>Ntch | three resonant peaks that turn into notches |

## I/O

Audio in (the AUX input and the sends of other tracks, or the track's audio as INSERT-FX), stereo out. Modulate
Morph (an LFO, an envelope, a CV) for the typical sweeps.

## License and credits

- PoleMorph.cpp: MIT (see [License](../../../README.md#license))
- Vowel formants after G. E. Peterson, H. L. Barney, Control Methods Used in a Study of the Vowels (1952),
  [JASA 24, 175](https://doi.org/10.1121/1.1906875)
- E-mu and Z-Plane are trademarks of their owners; PoleMorph is not affiliated with them.

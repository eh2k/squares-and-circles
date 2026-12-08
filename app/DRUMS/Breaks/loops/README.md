# DRUMS/Breaks: the loops

The loops of [DRUMS/Breaks](../README.md): `<Loop>.loop` here is the flash blob `DRUMS/<Loop>.loop` (app/index.json
`"data"`), offered by the parameter Loop by its name. 32 loops, 704 KB. No firmware image with the apps takes them
(`machine/make_firmware_full.py`, the web app's image, `app/upload.py`): recordings of others. The web app's
Extras, [Breaks] makes each of them from clean-breaks itself, the same bytes (`web-app/js/breaks.js`, `PRESETS`: the
names and options below), and writes the ones checked as `<Loop>.loop`.

| Loop | Recording | Bars | BPM | KB | clean-breaks, `--steps` | Level |
|---|---|---|---|---|---|---|
| Amen | The Winstons – Amen, Brother | 4 | 137.9 | 22 | `amen` 64, `--map`, `--warp` (below) | -0.1 dB |
| Action | Orange Krush – Action | 1 | 100.9 | 13 | `action` 16 | -0.7 dB |
| Apache | Michael Viner's Incredible Bongo Band – Apache (1)(Fixed-End) | 2 | 115.5 | 22 | `apache` 32 | -1.3 dB |
| Around | Mark Putney – Don't Come Around Here Anymore | 1 | 130.8 | 10 | `around` 16 | +20.8 dB |
| Boogie | Sound Experience – Boogie Woogie | 2 | 105.1 | 24 | `boogiewoogie` 32 | -0.4 dB |
| Delight | Sugarhill Gang – Rapper's Delight | 2 | 108.8 | 23 | `delight` 32 | -2.1 dB |
| DoinTheDo | Bobby Byrd Feat. The J.B's – Doin' The Do | 2 | 122.1 | 21 | `do` 32 | -0.5 dB |
| EelOil | The Bamboos – Eel Oil | 2 | 116.8 | 22 | `eeloil` 32 | +1.3 dB |
| FireEater | Rusty Bryant – Fire Eater (2) | 4 | 98.8 | 51 | `fireeater` 64 | +1.8 dB |
| FunkyDrum | James Brown – Funky Drummer (2) | 2 | 103.1 | 24 | `funkydrummer` 32 | -3.5 dB |
| Groove | Wilbur Bascomb & The Zodiac – Just A Groove In 'G' | 2 | 108.7 | 23 | `groove` 32 | +0.4 dB |
| HitOrMiss | Odetta – Hit Or Miss | 2 | 90.0 | 28 | `hitormiss` 32 | +0.4 dB |
| Hotline | Rance Allen Group – Hot Line To Jesus | 2 | 93.8 | 27 | `hotline` 32 | +1.4 dB |
| HungUp | Salt – Hung Up (1) | 2 | 85.8 | 29 | `hungup` 32 | -0.8 dB |
| Impeach | The Honeydrippers – Impeach The President | 1 | 95.8 | 13 | `impeach` 16 | -0.3 dB |
| King | Mantronix – King Of The Beats | 2 | 104.3 | 24 | `king` 32 | -1.8 dB |
| Kool | Kool & The Gang – Chocolate Buttermilk | 2 | 114.7 | 22 | `kool` 32 | -1.0 dB |
| MaryMary | The Monkees – Mary Mary | 2 | 126.8 | 20 | `marymary` 32 | +1.7 dB |
| MechMan | Jerry Butler – I'm Your Mechanical Man (101 Edit) | 1 | 108.2 | 12 | `mechanicalman` 16 | +0.2 dB |
| Movement | SL Troopers – Movement (2) | 2 | 123.1 | 21 | `movement` 32 | -1.8 dB |
| NOrleans | Nat Adderley – New Orleans | 2 | 116.4 | 22 | `neworleans` 32 | -1.3 dB |
| NewDay | Skull Snaps – It's A New Day | 2 | 95.7 | 26 | `newday` 32 | +0.2 dB |
| Riffin | M.c Duke – I'm Riffin (Smokin' Beats Small Edit) | 2 | 112.1 | 23 | `riffin` 32 | -1.2 dB |
| Rill | Little Richard – The Rill Thing | 2 | 78.7 | 32 | `rill` 32 | +2.5 dB |
| Ripple | Ripple – A Funky Song | 2 | 98.8 | 26 | `ripple` 32 | +0.0 dB |
| Sesame | Blowfly – Sesame Street (2) | 1 | 119.1 | 11 | `sesame` 16 | +0.0 dB |
| Sneakin | Tom Scott And The L.A. Express – Sneakin' In The Back | 2 | 95.5 | 26 | `sneakin` 32 | +0.0 dB |
| Sport | Lightnin' Rod – Sport | 1 | 120.3 | 11 | `sport` 16 | -0.5 dB |
| Squib | Tower Of Power – Squib Cakes | 2 | 111.5 | 23 | `squib` 32 | +2.7 dB |
| Swat | Rhythm Heritage – Theme From S.W.A.T (Hats) | 1 | 107.1 | 12 | `swat` 16 | +4.3 dB |
| Think | Lyn Collins – Think (4) | 1 | 114.4 | 11 | `think` 16 | +3.7 dB |
| UseMe | Bill Withers – Use Me (101 LoopFix) | 2 | 77.0 | 32 | `useme` 32 | -1.5 dB |

Bars and BPM: the bars from the WAV's length, the tempo between 75 and 140 BPM. Level: what the packer made the source
louder or softer, its peak as played at -1 dBFS (`--peak`): Around's source is quiet (-21.8 dBFS), the others are at
0 ... -4 dBFS. Action and Kool are mono.

## How they were made

All 32 are of [yaxu/clean-breaks](https://github.com/yaxu/clean-breaks/tree/main/sounds), each WAV saved as
`extern/samples/clean-breaks/<key>.wav` by its key of the collection's `strudel.json` (the table's column). The 31
besides the Amen are packed with the defaults (11 kHz, block ADPCM of 3 bits, a predictor of 4th order, the highs as
noise, the peak at -1 dBFS):

```
python3 app/DRUMS/Breaks/break_pack.py extern/samples/clean-breaks/<key>.wav --steps <16ths> --hf \
    --out app/DRUMS/Breaks/loops/<Loop>.loop
```

They are as the collection cut them, a bar or more exactly: no `--map` (all their 16ths stored) and no `--warp` (the
drummer's timing and swing as recorded; Think's below). Each blob keeps its command (`break_pack.py`'s info).

### Amen

From `amen` of clean-breaks (`The_Winstons_-_Amen_Brother`, 44.1 kHz stereo, its 4 bars exactly), with options of
its own:

```
python3 app/DRUMS/Breaks/break_pack.py extern/samples/clean-breaks/amen.wav --steps 64 --slice 1200 --bits 3 \
    --map 16-21,6-15,16-21,6-15,16-21,6-9,42-63 --warp 0:0,4:14,12:23,20:33,28:36,36:38,44:33,52:27,60:13 \
    --hf --order 4 --out app/DRUMS/Breaks/loops/Amen.loop
```

- **On the grid** (`--warp`): the drummer drifts against an even grid of 16ths, bar 1 from on time to 30 ms late,
  bars 2 and 3 are 36 ... 40 ms late, bar 4 catches up. The packer reads the recording that much later there (a
  marker every half bar, linear between), so the hits are on the clock's 16ths within 12 ms: the kick at the start
  of bars 1 ... 3 at +3, +6, +3 ms (+3, +37, +41 ms before). The speed it reads at varies with it, mostly under
  1.5 %, 3 % in the first and the last beat.
- **38 of the 64 16ths stored** (`--map`): bars 1 and 2 are the same, the first six 16ths of the recording's bar 2 and
  the last ten of its bar 1. The recording's bar 1 begins with the band's last chord ringing out, a horn's tone of
  577 Hz with its harmonics over the first beat and the bass (140 ... 215 Hz) in its second 16th: no first beat of the
  loop has it. The cut is after the snare on 2, not at its attack. Bar 3 begins as they do and is its own from its
  11th 16th on, bar 4 is its own.
- **11.03 kHz** (a 16th 1200 samples, the band to 5 kHz), **block ADPCM of 3 bits**, a predictor of 4th order:
  24.6 dB SNR, 20 KB; **the highs as noise** above 5 kHz, their level 1.4 KB.

Other choices, the same tool (data alone; `W` is the `--warp` above, `M` the `--map`):

| Options | Data | |
|---|---|---|
| `--slice 1200 --bits 3 M W --hf --order 4` | 21.4 KB | the one in the repository |
| the same with `--map 0-15,16-21,6-15,16-21,6-9,42-63` | 24.8 KB | bar 1 as recorded, the band's last chord over its first beat |
| the same with `--map 16-21,6-15,16-21,6-15,32-63` | 27 KB | bars 3 and 4 all their own |
| the same with `--map 0-15,16-17@30,2-15,32-63`, no `--warp` | 28 KB | the recording's own timing (`@30`: that range 30 ms later) |
| the same with `--order 2` | 21.2 KB | 1.1 dB less SNR |
| the same with `--hf-step 2` | 20.7 KB | a level of the highs every 2.9 ms, not 1.45 ms |
| `--slice 1552 --bits 3 M W --hf --hf-step 2 --order 4` | 26.7 KB | 14.27 kHz (the band to 6.4 kHz), about 1 dB less SNR |
| `--slice 928 --bits 4 --map 0-15,0-15,32-63 --hf` | 26 KB | 8.53 kHz, less noise, the highs from 3.8 kHz |
| `--slice 1680 --bits 2 --map 0-15,0-15,32-63 --hf` | 28 KB | 15.44 kHz, more noise, the highs from 7 kHz |
| `--slice 1744 --bits 4 --hf` | 66 KB | 16.03 kHz, all 4 bars |
| `--slice 2400 --bits 4` | 86 KB | 22.06 kHz, all 4 bars, no highs above 10 kHz |
| `--slice 4800 --bits 16 --map 0-15,0-15,32-63` | 461 KB | the recording raw (16 bits, 44.12 kHz): a reference |

Tried and left out (`break_pack.py`, the comments of `encode()` and of the highs): a trellis, noise shaping, 2, 3 or
4 bits a block, an EQ fitted to the recording, the highs as shifted or octaved copies of the band below.

### Think

From `think` of clean-breaks (44.1 kHz stereo, the bar exactly), as the others:

```
python3 app/DRUMS/Breaks/break_pack.py extern/samples/clean-breaks/think.wav --steps 16 --hf \
    --out app/DRUMS/Breaks/loops/Think.loop
```

- **Swung**: its 16ths on the beats and the 8ths are on the grid (within 10 ms), the ones between come 40 ... 55 ms
  late, nearly triplets. Kept as recorded: no `--warp` (the bar does not drift) and no `--map` (all 16 16ths stored).
  In Slice a late hit stays in its 16th, as late in it.
- **11 kHz** (a 16th 1440 samples, the band to 4.9 kHz), **block ADPCM of 3 bits**, a predictor of 4th order:
  23.5 dB SNR, 9.8 KB; **the highs as noise** above 4.9 kHz (to 17 kHz), their level 0.7 KB.
- **The level**: the source peaks at -4.3 dBFS, made 3.7 dB louder (the player's peak at -1 dBFS).

## License and credits

- The Amen break: The Winstons, "Amen, Brother" (1969), drums by G. C. Coleman.
- The loops: the recordings named in the table, from [yaxu/clean-breaks](https://github.com/yaxu/clean-breaks), which
  gives no license. They are not part of the MIT license.
- Made by `break_pack.py` of [DRUMS/Breaks](../README.md) (© 2026 E.Heidt, MIT license, see
  [License](../../../../README.md#license)).

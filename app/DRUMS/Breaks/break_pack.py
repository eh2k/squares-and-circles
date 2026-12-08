#!/usr/bin/env python3
# A drum loop packed for DRUMS/Breaks: a flash blob "!LOOP" (write_blob()), which the app offers by its parameter
# Loop (app/DRUMS/Breaks/loops/<name>.loop the blob DRUMS/<name>.loop). Resampled so that a 16th is SLICE samples,
# the 16ths that the step map stores, coded as block ADPCM, the highs as the level of noise: small enough for the flash
# of an O_C T4.0.
#
#   python3 app/DRUMS/Breaks/break_pack.py WAV --steps N [--rate HZ | --slice N] [--bits B] [--order 2|4] [--map MAP]
#                                           [--warp W] [--hf] [--hf-step N] [--peak DB | --gain DB] [--pcm FILE]
#                                           [--out FILE.loop] [--wav OUT.wav] [--kernel break_kernel.h]
#
# A loop's own command is in the README of the loops (app/DRUMS/Breaks/loops/README.md) and in the blob (its info).
# The Amen:
#   python3 app/DRUMS/Breaks/break_pack.py extern/samples/clean-breaks/amen.wav --steps 64 --slice 1200 --bits 3 \
#       --map 16-21,6-15,16-21,6-15,16-21,6-9,42-63 --warp 0:0,4:14,12:23,20:33,28:36,36:38,44:33,52:27,60:13 \
#       --hf --order 4 --out app/DRUMS/Breaks/loops/Amen.loop
#
# WAV: the loop, its 16ths exactly (16-bit, any rate, mono or stereo: mixed), its length in 16ths --steps.
# --rate HZ   the stored rate (11025): a 16th the nearest multiple of 16 samples to it; --slice N those samples a 16th
#             itself (a multiple of 16): for the Amen (137.9 BPM) 1200 = 11.03 kHz, 1744 = 16.03 kHz, 2400 = 22.06 kHz
# --bits B    2, 3 or 4 bits a sample of the ADPCM (3), and a byte a block of 16 (2.5, 3.5, 4.5 bits a sample); 16: the
#             samples raw (int16, no ADPCM): a reference, --slice 4800 the Amen's 44.1 kHz; with --pcm FILE the
#             stored samples from a file (the result of an encoder tried, to listen to it in the app)
# --map MAP   the 16th of the source of each step of the loop as played (1 ... 128 steps; without: all, as recorded), as
#             ranges: "0-63" (all), "0-15,0-15,32-63" (bar 2 = bar 1: steps 0-15 from 0-15, steps 16-31 again from
#             0-15, then 32-63); each range takes the next steps; "@ms" after a range cuts it that much later from the
#             source: "0-15,16-17@30,2-15,32-63" bar 2 = bar 1 but its first two 16ths, 30 ms later.
#             The Amen's: the recording's bar 1 begins with the band's last chord ringing out (measured with --warp
#             against bars 2 and 3: in its 16ths 0 ... 3 10 ... 32 tones a 16th they do not have, a horn at 577 Hz
#             with its harmonics and the bass at 140 ... 215 Hz in 16th 1; from 16th 4 on 0 ... 3, as bars 2 and 3
#             against the others). So bars 1, 2 and 3 begin with bar 2's 16ths 16 ... 21 and go on with bar 1's
#             from 6: the cut after the snare on 2, a quiet place, not at its attack
# --order     the predictor's order, 2 or 4 (4: +1.1 dB SNR at 11 kHz, 3 bits; 288 bytes more for the Amen)
# --hf        the highs above the ADPCM's band (0.45 of the stored rate) as noise of their level (below); --hf-step N:
#             a level for N blocks of 16 samples, not for each
# --warp W    the source's drift against an even grid of 16ths taken out: "16th:ms,..." where it is late by how much,
#             linear between (and around the loop); it is read that much later there, a little faster or slower. The
#             Amen's: its hits (kick under 150 Hz, snare 0.7 ... 3 kHz, ride over 6 kHz) measured against the grid,
#             bar 1 from on time to 30 ms late, bars 2 and 3 36 ... 40 ms late, bar 4 catching up; with it all within
#             12 ms, and a bar's 16ths fit another bar's (--map) without an "@ms"
# --peak DB   the loop's peak as the app plays it (-1 dBFS): the source made louder or softer for it, measured on
#             play() (a loop at 0 dBFS clipped by up to 2.5 dB in the app: ADPCM's error, the interpolation, the
#             highs); --gain DB the source that much louder instead (the blob's info has the gain --peak found)
# --out       the blob <name>.loop (at most 9 characters before .loop: the app's label); --wav the app's sound at
#             the loop's own tempo, 48 kHz (play()): to listen to, and for the check of the highs; --kernel the app's
#             interpolation (break_kernel.h, the same for all loops)
#
# The format (decoded by Breaks.cpp, bit for bit as decode_block() here):
# - The stored 16ths one after the other, SLICE samples each, in blocks of 16 samples: a byte (the predictor in the
#   upper 3 bits, the scale's index in the lower 5) and 16 codes of B bits, LSB first.
# - A sample: s = clamp16(((c1 * s1 + ... + cN * sN) >> 12) + (((2 * code + 1) * scale) >> 1)), code signed B bits,
#   (c1 ... cN) the predictor (Q12, 8 of them, fitted to the loop; N = 2, --order 4), s1 ... sN the samples before.
# - s1 ... sN at the start of each stored 16th are in the blob's hist: playback may begin at any 16th.
# - The encoder takes for each block the predictor and scale with the least error (closed loop).
# - Each stored 16th's lead (attack_leads()): how many blocks before its start its attack begins, and the predictor's
#   samples there: where Beats and Slice start it (version 2 of the blob).
# - The blob: write_blob(), its header Breaks.cpp's loop_header.

import argparse
import array
import math
import os
import struct
import sys
import wave

BLOCK = 16
SCALES = [max(1, int(round(2 ** (i / 2)))) for i in range(32)]  # 3 dB steps, 1 ... 46341
MAX_STEPS = 128  # the steps of a loop as played (Breaks.cpp MAX_STEPS)


def read_wav(path):
    with wave.open(path, "rb") as w:
        ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    if width != 2:
        raise SystemExit("%s: 16-bit WAV expected" % path)
    a = array.array("h", raw)
    if sys.byteorder == "big":
        a.byteswap()
    return rate, [sum(a[i:i + ch]) / ch for i in range(0, len(a), ch)]


def bessel_i0(x):
    s, t, k = 1.0, 1.0, 1
    while t > 1e-12 * s:
        t *= (x / (2 * k)) ** 2
        s += t
        k += 1
    return s


def parse_warp(spec, steps):
    """"0:4,4:15,12:25" -> [(16th, ms), ...]: where the loop is late against an even grid of 16ths (its drummer's
    tempo drifts), sorted, as a loop (the first one again steps 16ths on)"""
    m = sorted((float(a), float(b)) for a, b in (part.split(":") for part in spec.split(",")))
    return m + [(m[0][0] + steps, m[0][1])]


def warp_ms(warp, u, steps):
    """the ms the source is late at the 16th u (0 ... steps): linear between the markers"""
    if not warp:
        return 0.0
    if u < warp[0][0]:
        u += steps
    for (a, da), (b, db) in zip(warp, warp[1:]):
        if a <= u <= b:
            return da + (db - da) * (u - a) / (b - a) if b > a else da
    return warp[-1][1]


def resample_loop(x, n_out, zeros=16, beta=8.0, cutoff=0.45, pos=None):
    """x (a loop) to n_out samples over the same time, a Kaiser-windowed sinc; cutoff in the lower rate's fs. pos(n):
    where in x the output sample n is (--warp), else n * len(x) / n_out"""
    n_in = len(x)
    ratio = n_in / n_out  # input samples per output sample
    fc = cutoff * min(1.0, 1.0 / ratio)  # cycles per input sample
    half = zeros / (2 * fc)  # half width of the kernel, input samples
    res = 256  # table points per input sample
    table = []
    i0b = bessel_i0(beta)
    for k in range(int(half * res) + 2):
        t = k / res
        if t >= half:
            table.append(0.0)
            continue
        s = 2 * fc * (math.sin(2 * math.pi * fc * t) / (2 * math.pi * fc * t) if t else 1.0)
        table.append(s * bessel_i0(beta * math.sqrt(1 - (t / half) ** 2)) / i0b)
    out = []
    for n in range(n_out):
        t = pos(n) if pos else n * ratio
        lo, hi = math.ceil(t - half), math.floor(t + half)
        acc = 0.0
        for i in range(lo, hi + 1):
            d = abs(i - t) * res
            j = int(d)
            f = d - j
            acc += x[i % n_in] * (table[j] + (table[j + 1] - table[j]) * f)
        out.append(acc)
    return out


def parse_map(spec, steps):
    """"0-15,16-17@30,2-15,32-63" -> [(16th, ms), ...] a step each: the 16ths of the source (0 ... steps - 1), each
    range taking the next steps; "@ms" cut that much later from the source (the drummer late there). None: all"""
    if not spec:
        return [(k, 0.0) for k in range(steps)]
    m = []
    for part in spec.split(","):
        part, _, ms = part.partition("@")
        a, _, b = part.partition("-")
        a, b = int(a), int(b or a)
        if not 0 <= a <= b < steps:
            raise SystemExit("--map: %s not in the 16ths 0 ... %d of the source" % (part, steps - 1))
        m.extend((k, float(ms or 0)) for k in range(a, b + 1))
    if not 1 <= len(m) <= MAX_STEPS:
        raise SystemExit("--map: %d steps, not 1 ... %d" % (len(m), MAX_STEPS))
    return m


def fit_predictors(sig, n=8, iters=30):
    """8 pairs (c1, c2), Q12: the per-block 2nd-order LPC of the break, clustered by energy-weighted k-means."""
    pts = []
    for b in range(BLOCK * 2, len(sig) - BLOCK, BLOCK):
        seg = sig[b - 2:b + BLOCK]
        r0 = sum(v * v for v in seg[2:]) + 1e-9
        r11 = sum(seg[i - 1] * seg[i - 1] for i in range(2, len(seg))) + 1e-9
        r22 = sum(seg[i - 2] * seg[i - 2] for i in range(2, len(seg))) + 1e-9
        r12 = sum(seg[i - 1] * seg[i - 2] for i in range(2, len(seg)))
        p1 = sum(seg[i] * seg[i - 1] for i in range(2, len(seg)))
        p2 = sum(seg[i] * seg[i - 2] for i in range(2, len(seg)))
        det = r11 * r22 - r12 * r12
        if abs(det) < 1e-9:
            continue
        c1 = (p1 * r22 - p2 * r12) / det
        c2 = (p2 * r11 - p1 * r12) / det
        if abs(c1) > 1.99 or abs(c2) > 0.99:
            continue
        pts.append((c1, c2, r0))
    cent = [(0.0, 0.0), (0.9375, 0.0), (1.90625, -0.9375), (1.796875, -0.8125), (1.53125, -0.859375),
            (1.2, -0.4), (0.5, 0.0), (1.95, -0.97)][:n]
    for _ in range(iters):
        acc = [[0.0, 0.0, 0.0] for _ in cent]
        for c1, c2, w in pts:
            k = min(range(len(cent)), key=lambda j: (c1 - cent[j][0]) ** 2 + (c2 - cent[j][1]) ** 2)
            acc[k][0] += c1 * w
            acc[k][1] += c2 * w
            acc[k][2] += w
        cent = [(a / w, b / w) if w > 0 else c for (a, b, w), c in zip(acc, cent)]
    cent[0] = (0.0, 0.0)  # no prediction, for the first block after a reset and for noise
    return [(int(round(c1 * 4096)), int(round(c2 * 4096))) for c1, c2 in cent]


COEF_SUM_MAX = 15.5  # the sum of |c| a predictor may have: the decoder's sum in int32 (|c| * 32768 * 4096 each)


def solve(m, y):
    """m x = y, Gaussian elimination; None when singular"""
    n = len(y)
    a = [row[:] + [y[i]] for i, row in enumerate(m)]
    for i in range(n):
        piv = max(range(i, n), key=lambda r: abs(a[r][i]))
        a[i], a[piv] = a[piv], a[i]
        if abs(a[i][i]) < 1e-9:
            return None
        for r in range(n):
            if r != i:
                f = a[r][i] / a[i][i]
                for c in range(i, n + 1):
                    a[r][c] -= f * a[i][c]
    return [a[i][n] / a[i][i] for i in range(n)]


def fit_predictors_n(sig, order, n=8, iters=25):
    """8 predictors of the order, Q12: the per-block LPC of the break, clustered by energy-weighted k-means (the first
    no prediction); each with a sum of |c| under COEF_SUM_MAX"""
    pts = []
    for b in range(order + BLOCK, len(sig) - BLOCK, BLOCK):
        seg = sig[b - order:b + BLOCK]
        m = [[sum(seg[i - 1 - a] * seg[i - 1 - c] for i in range(order, len(seg))) + (1e-3 if a == c else 0)
              for c in range(order)] for a in range(order)]
        y = [sum(seg[i] * seg[i - 1 - a] for i in range(order, len(seg))) for a in range(order)]
        c = solve(m, y)
        if c is None or sum(abs(v) for v in c) > COEF_SUM_MAX:
            continue
        pts.append((c, sum(v * v for v in seg[order:])))
    cent = [[0.0] * order] + [pts[(i * 977) % len(pts)][0] for i in range(1, n)]
    for _ in range(iters):
        acc = [[0.0] * (order + 1) for _ in cent]
        for c, w in pts:
            k = min(range(n), key=lambda j: sum((c[d] - cent[j][d]) ** 2 for d in range(order)))
            for d in range(order):
                acc[k][d] += c[d] * w
            acc[k][order] += w
        cent = [[a[d] / a[order] for d in range(order)] if a[order] > 0 else cc for a, cc in zip(acc, cent)]
    cent[0] = [0.0] * order
    out = []
    for c in cent:
        q = [int(round(v * 4096)) for v in c]
        assert sum(abs(v) for v in q) * 32768 < 2 ** 31, "predictor sum"
        out.append(tuple(q))
    return out


def clamp16(v):
    return -32768 if v < -32768 else 32767 if v > 32767 else v


def block_bytes(bits):
    """a block of 16 samples: a byte and the codes; raw (16): the samples alone"""
    return BLOCK * 2 if bits == 16 else 1 + BLOCK * bits // 8


def encode(sig, coefs, bits, slice_len):
    """The stored samples -> (data bytes, hist per slice, decoded samples). Tried and left out (2026-12-05, 11 kHz,
    3 bits, the same bytes): a trellis (8 paths, the codes beside the nearest too) +0.1 dB SNR; noise feedback with the
    block's predictor as the spectrum (1 / A(z / 0.5 ... 0.7)) the noise moved under 1.5 kHz, worse; Lloyd-Max levels
    +0.1 dB; a predictor of 4th order +0.7 dB (taken: --order 4); 2, 3 or 4 bits a block by rate-distortion, with 2
    bits a block and an offset a 16th to tell them, the same bytes: +2.3 dB SNR, but the quiet third of the blocks
    4.5 dB worse (18.2 -> 13.7 dB, where the noise is heard), the loud third 2.6 dB better (where the hit masks it);
    weighted by 1 / sqrt(energy) nothing left of it"""
    qmax, qmin = (1 << (bits - 1)) - 1, -(1 << (bits - 1))
    order = len(coefs[0])
    data = bytearray()
    hist = []
    dec = []
    h = [0] * order  # the decoder's samples before, the last first
    for b in range(0, len(sig), BLOCK):
        if b % slice_len == 0:
            hist.append(tuple(h))
        blk = sig[b:b + BLOCK]
        best = None
        for p, c in enumerate(coefs):
            # the residual's size with this predictor on the original: the scale to start from
            e, emax = list(h), 0.0
            for v in blk:
                emax = max(emax, abs(v - (sum(c[k] * e[k] for k in range(order)) >> 12)))
                e = [clamp16(int(round(v)))] + e[:-1]
            si0 = 0
            while si0 < 31 and SCALES[si0] * (qmax + 0.5) < emax:
                si0 += 1
            for si in (si0 - 1, si0, si0 + 1):
                if si < 0 or si > 31:
                    continue
                sc = SCALES[si]
                a, err, codes, out = list(h), 0.0, [], []
                for v in blk:
                    pred = sum(c[k] * a[k] for k in range(order)) >> 12
                    q = int(math.floor((v - pred) / sc))  # midrise: levels (q + 0.5) * scale
                    q = qmin if q < qmin else qmax if q > qmax else q
                    s = clamp16(pred + (((2 * q + 1) * sc) >> 1))
                    err += (v - s) ** 2
                    codes.append(q)
                    out.append(s)
                    a = [s] + a[:-1]
                    if best is not None and err >= best[0]:
                        break
                if best is None or (len(out) == len(blk) and err < best[0]):
                    best = (err, p, si, codes, out)
        _, p, si, codes, out = best
        data.append((p << 5) | si)
        word = 0
        for j, c in enumerate(codes):
            word |= (c & ((1 << bits) - 1)) << (j * bits)
        data += word.to_bytes(BLOCK * bits // 8, "little")
        dec.extend(out)
        h = (out[::-1] + h)[:order]
    return data, hist, dec


def seg_snr_db(ref, x, n=64):
    """the mean of the SNRs of blocks of n samples (-10 ... 60 dB each): the noise in the quiet parts counts"""
    v = []
    for i in range(0, len(ref) - n + 1, n):
        s = sum(a * a for a in ref[i:i + n])
        if s < n:  # silence
            continue
        e = sum((a - b) ** 2 for a, b in zip(ref[i:i + n], x[i:i + n]))
        v.append(min(60.0, max(-10.0, 10 * math.log10(s / (e + 1e-9)))))
    return sum(v) / max(1, len(v))


def decode_block(data, off, coefs, bits, h):
    """The decoder of Breaks.cpp, for the check: h the samples before (the last first)"""
    hdr = data[off]
    c = coefs[hdr >> 5]
    sc = SCALES[hdr & 31]
    word = int.from_bytes(data[off + 1:off + 1 + BLOCK * bits // 8], "little")
    out = []
    h = list(h)
    for j in range(BLOCK):
        q = (word >> (j * bits)) & ((1 << bits) - 1)
        if q >= 1 << (bits - 1):
            q -= 1 << bits
        s = clamp16((sum(c[k] * h[k] for k in range(len(c))) >> 12) + (((2 * q + 1) * sc) >> 1))
        out.append(s)
        h = [s] + h[:-1]
    return out


def snr_db(ref, x):
    e = sum((a - b) ** 2 for a, b in zip(ref, x))
    return 10 * math.log10(sum(a * a for a in ref) / (e + 1e-9))


# --- the highs above the ADPCM's band (--hf): not stored but made of noise, as SBR does. Above 7 kHz the break is the
# noise of cymbals and snare, its spectrum's shape the same all the time (the bands' shares vary by 0.4 ... 1.9 dB):
# the level of all above the ADPCM's cutoff, a 4-bit value (3 dB steps) a block of 16 stored samples, and a fixed
# color, a 4th-order highpass at that cutoff and a 4th-order lowpass fitted to the break. The app makes white noise at
# 48 kHz through both filters (their corners times its speed), normalized (AMEN_HF_NORM) and times the level.
# Tried and left out (2026-12-05, by ear: the noise sounded best): an EQ on the output fitted to the original's spectrum
# (the long-term spectrum within 0.2 dB, each hit's not), and the highs made as SBR does, copies of the band c/2 ... c
# shifted up by c/2 and c, or an octave up (z^2 of its analytic signal): the cymbals' partials there, but distorted.

HF_Q = (0.5411961, 1.3065630)  # Butterworth of 4th order: two biquads


def biquad_coefs(kind, f, fs, q):
    """RBJ's biquad (Breaks.cpp biquad_set() the same): b0, b1, b2, a1, a2 normalized"""
    w = 2 * math.pi * f / fs
    c, a = math.cos(w), math.sin(w) / (2 * q)
    if kind == "lp":
        b0, b1, b2 = (1 - c) / 2, 1 - c, (1 - c) / 2
    else:
        b0, b1, b2 = (1 + c) / 2, -(1 + c), (1 + c) / 2
    a0 = 1 + a
    return b0 / a0, b1 / a0, b2 / a0, -2 * c / a0, (1 - a) / a0


def butter4(sig, kind, f, fs):
    for q in HF_Q:
        b0, b1, b2, a1, a2 = biquad_coefs(kind, f, fs, q)
        out = []
        z1 = z2 = 0.0
        for v in sig:  # transposed direct form II
            y = b0 * v + z1
            z1 = b1 * v - a1 * y + z2
            z2 = b2 * v - a2 * y
            out.append(y)
        sig = out
    return sig


def noise(n, seed=22222):
    """xorshift32 as Breaks.cpp, -1 ... 1"""
    out = []
    s = seed
    for _ in range(n):
        s ^= (s << 13) & 0xFFFFFFFF
        s ^= s >> 17
        s ^= (s << 5) & 0xFFFFFFFF
        out.append((s - (1 << 32) if s >= 1 << 31 else s) / 2147483648.0)
    return out


def energy(sig):
    return sum(v * v for v in sig) / max(1, len(sig))


def hf_fit(src, rate_in, cutoff):
    """the lowpass corner whose noise has the break's share of [cutoff, 1.6 cutoff] in all above cutoff; the norm"""
    hp = butter4(src, "hp", cutoff, rate_in)
    share_src = energy(butter4(hp, "lp", 1.6 * cutoff, rate_in)) / energy(hp)
    n = noise(48000)
    hp_n = butter4(n, "hp", cutoff, SAMPLE_RATE)
    best = None
    f2 = cutoff * 1.1
    while f2 < 20000:
        lp_n = butter4(hp_n, "lp", f2, SAMPLE_RATE)
        share = energy(butter4(lp_n, "lp", 1.6 * cutoff, SAMPLE_RATE)) / energy(lp_n)
        d = abs(10 * math.log10(share / share_src))
        if best is None or d < best[0]:
            best = (d, f2, 1 / math.sqrt(energy(lp_n[4800:])))
        f2 += 250
    return hp, best[1], best[2]


def hf_levels(hp, rate_in, n_out, slice_len, starts, pos=None, step=1):
    """the level (RMS, LSBs) of the highs in each stored block (starts: the stored 16ths' first samples in the
    resampled break; pos(n): where in the source the resampled sample n is); step: one level for that many blocks, in
    the order they are stored; quantized as 4 bits, 3 dB steps under the loudest"""
    span = len(hp) / n_out  # source samples a stored sample
    if pos is None:
        pos = lambda n: n * span
    eng = []
    for st in starts:
        for j in range(0, slice_len, BLOCK):
            a = int(pos(st + j))
            b = max(a + 1, int(pos(st + j + BLOCK)))
            eng.append(energy([hp[i % len(hp)] for i in range(a, b)]))
    lev = [math.sqrt(sum(eng[i:i + step]) / len(eng[i:i + step])) for i in range(0, len(eng), step)]
    e0 = max(lev) / 2 ** 7  # level 15 the loudest, 1 42 dB under it, 0 none
    q = [0 if e < e0 * 2 ** -0.25 else min(15, max(1, int(round(2 * math.log2(e / e0))) + 1)) for e in lev]
    return e0, q


def hf_level(e0, q):
    return 0.0 if q == 0 else e0 * 2 ** ((q - 1) / 2)


SAMPLE_RATE = 48000

# the app's interpolation between the stored samples (it plays them slower than 48 kHz, always): a windowed sinc of
# KERNEL_TAPS taps, cut at the resampler's 0.45 of the stored rate, at the nearest of KERNEL_PHASES phases, its taps
# int16 (Q14, a row's sum 1: the app sums int16 * int16 in an int32). The kernel is even, the row of the phase 1 - f
# the row of f reversed: half of the rows stored. On the break 52.8 dB SNR against the kernel at the very phase
# (28 dB under the ADPCM's noise); 32 phases between two (linear, float) had 80.6 dB at twice the table and the sums.
# 4-point Hermite left the band's mirror image above the stored Nyquist (16 kHz stored: 8 ... 14 kHz 4 ... 7 dB under
# the original's level there): no highs of the break, but its 2 ... 6 kHz mirrored
KERNEL_TAPS = 16
KERNEL_PHASES = 64
KERNEL_ONE = 16384


def kernel_table():
    """the rows of the phases 0 ... KERNEL_PHASES / 2: the taps of the samples i - 7 ... i + 8 at t = i + f"""
    half = KERNEL_TAPS // 2
    beta = 7.0
    fc = 0.45  # cycles a stored sample
    i0b = bessel_i0(beta)
    rows = []
    for p in range(KERNEL_PHASES // 2 + 1):
        f = p / KERNEL_PHASES
        row = []
        for k in range(-half + 1, half + 1):
            d = k - f
            s = 2 * fc * (math.sin(2 * math.pi * fc * d) / (2 * math.pi * fc * d) if d else 1.0)
            w = d / half
            row.append(s * bessel_i0(beta * math.sqrt(max(0.0, 1 - w * w))) / i0b)
        g = sum(row)
        q = [int(round(v / g * KERNEL_ONE)) for v in row]
        q[max(range(KERNEL_TAPS), key=lambda i: q[i])] += KERNEL_ONE - sum(q)
        assert sum(abs(v) for v in q) * 32768 < 2 ** 31, "kernel sum"
        rows.append(q)
    return rows


KERNEL = kernel_table()


def interp(x, t):
    """the app's read(): x a loop"""
    n = len(x)
    i = math.floor(t)
    p = int((t - i) * KERNEL_PHASES + 0.5)
    h = KERNEL[p] if p <= KERNEL_PHASES // 2 else KERNEL[KERNEL_PHASES - p][::-1]
    acc = 0
    for k in range(KERNEL_TAPS):
        acc += x[(i - KERNEL_TAPS // 2 + 1 + k) % n] * h[k]
    return acc / KERNEL_ONE


def play(r, seconds=None):
    """the app's sound at the break's own tempo (as Slice, Pitch 0, without the slices' fades), 48 kHz: the decoded
    samples through the app's interpolation, plus the highs of --hf; for listening and for the check of their level"""
    x = r["played"]
    n_in = len(x)
    inc = r["rate"] / SAMPLE_RATE
    n = int(n_in / inc) if seconds is None else int(seconds * SAMPLE_RATE)
    out = [interp(x, k * inc) for k in range(n)]
    if r.get("hf"):
        hf = r["hf"]
        lev = [hf_level(hf["e0"], hf["q"][(r["map"][s] * (r["slice"] // BLOCK) + b) // hf["step"]])
               for s in range(len(r["map"])) for b in range(r["slice"] // BLOCK)]
        nz = butter4(butter4(noise(n), "hp", hf["cutoff"], SAMPLE_RATE), "lp", hf["lp"], SAMPLE_RATE)
        nb = len(lev)
        for k in range(n):
            u = (k * inc) / BLOCK - 0.5  # between the blocks' centers
            j = math.floor(u)
            f = u - j
            e = lev[j % nb] + (lev[(j + 1) % nb] - lev[j % nb]) * f
            out[k] += nz[k] * e * hf["norm"]
    return out


LEAD_S = 0.012  # an attack this much before its 16th at most (the Amen's hits after --warp within 12 ms)


def attack_leads(sig, starts, cont, rate):
    """Each stored 16th's lead, blocks: how early its attack begins before the 16th's start (the drummer early, a hit
    of the Amen up to 5 ms; in the stored 16th before it, its last ms). Beats and Slice start a 16th there and end the
    one before it there: played at another tempo, the 16th before it no longer plays the attack's first ms before the
    step (a flam: 14 of the Amen's 64 16ths, its hits on the 8ths, at 120 BPM 16 ms early, 2026-12-06). The level of
    the highs (the first difference's energy) a block: the attack begins at the first block of the LEAD_S before the
    start above 4 times the level before that (6 dB) and a 16th of the highest block from there to 2 blocks after the
    start, when that is 8 times (9 dB) the level before. Only where the stored 16th before it goes on into it in the
    recording (cont): elsewhere the samples before the start are not stored. sig the resampled loop, starts the stored
    16ths' first samples in it"""
    n = len(sig)
    b = max(1, int(LEAD_S * rate) // BLOCK)

    def level(st, j):
        s = 0.0
        for m in range(st + j * BLOCK, st + (j + 1) * BLOCK):
            d = sig[m % n] - sig[(m - 1) % n]
            s += d * d
        return s

    out = []
    for i, st in enumerate(starts):
        lead = 0
        if cont[i - 1]:
            base = sum(level(st, j) for j in range(-b - 4, -b)) / 4
            peak = max(level(st, j) for j in range(-b, 2))
            if peak > 8 * base:
                thr = max(4 * base, peak / 16)
                for j in range(-b, 0):
                    if level(st, j) > thr:
                        lead = -j
                        break
        out.append(lead)
    return out


def pack(src, rate_in, slice_len, bits, steps_map, src_steps=64, cache=None, hf=False, order=2, pcm=None, warp=None,
         hf_step=1):
    """the loop src (its src_steps 16ths) packed: a dict of what write_blob() writes and of the checks"""
    n_out = src_steps * slice_len
    # where in the source the resampled sample n is: evenly, or with the source's lateness there (--warp)
    pos = (lambda n: (n / n_out + warp_ms(warp, n * src_steps / n_out, src_steps) * rate_in / 1000 / len(src))
           * len(src)) if warp else None
    key = (len(src), n_out, str(warp))
    if cache is not None and key in cache:
        sig = cache[key]
    else:
        sig = resample_loop(src, n_out, pos=pos)
        if cache is not None:
            cache[key] = sig
    rate = n_out * rate_in / len(src)
    # the stored 16ths, (16th, ms) in the order of the source; their first samples in the resampled break (a loop)
    stored = sorted(set(steps_map))
    starts = [k * slice_len + int(round(ms * rate / 1000)) for k, ms in stored]
    store_sig = [sig[(st + i) % n_out] for st in starts for i in range(slice_len)]
    # a stored 16th whose next one goes on in the source (the loop's end into its start too): the app plays on there,
    # elsewhere it crossfades (Tape) or ends the slice before (Slice)
    cont = [stored[(i + 1) % len(stored)] == ((k + 1) % src_steps, ms) for i, (k, ms) in enumerate(stored)]
    if bits == 16:  # raw: int16 little-endian, no ADPCM (a reference, too large for the O_C T4.0)
        coefs = [tuple([0] * order)] * 8
        # pcm: the stored samples from elsewhere (an encoder tried before the app decodes its format: its result)
        dec = [clamp16(int(round(v))) for v in store_sig] if pcm is None else list(pcm)
        assert len(dec) == len(store_sig), "pcm: %d samples, not %d" % (len(dec), len(store_sig))
        data = b"".join(v.to_bytes(2, "little", signed=True) for v in dec)
        hist = [tuple([0] * order)] * len(stored)
    else:
        coefs = fit_predictors(store_sig) if order == 2 else fit_predictors_n(store_sig, order)
        data, hist, dec = encode(store_sig, coefs, bits, slice_len)
    # check the decoder from each slice's start
    bpb = block_bytes(bits)
    for k in range(len(stored) if bits != 16 else 0):
        h = list(hist[k])
        for b in range(slice_len // BLOCK):
            out = decode_block(data, (k * slice_len // BLOCK + b) * bpb, coefs, bits, h)
            assert out == dec[k * slice_len + b * BLOCK:k * slice_len + (b + 1) * BLOCK], "decoder mismatch"
            h = (out[::-1] + h)[:len(h)]
    index = {k: i for i, k in enumerate(stored)}
    smap = [index[k] for k in steps_map]
    played = [v for i in smap for v in dec[i * slice_len:(i + 1) * slice_len]]
    ref_store = [int(round(v)) for v in store_sig]
    # the leads (attack_leads()) and the decoder's samples before each lead's start (the last first): where Beats and
    # Slice start a 16th. A lead 0: the 16th's own hist
    lead = attack_leads(sig, starts, cont, rate)
    total = len(stored) * slice_len
    lead_hist = [tuple(dec[(i * slice_len - l * BLOCK - 1 - k) % total] for k in range(len(hist[i]))) if l else hist[i]
                 for i, l in enumerate(lead)]
    r = dict(rate=rate, slice=slice_len, bits=bits, coefs=coefs, data=data, hist=hist, map=smap, cont=cont,
             lead=lead, lead_hist=lead_hist,
             stored=len(stored), played=played, snr=snr_db(ref_store, dec), seg=seg_snr_db(ref_store, dec), sig=sig,
             hf=None)
    if hf:
        cutoff = 0.45 * rate  # the resampler's (resample_loop())
        hp, lp, norm = hf_fit(src, rate_in, cutoff)
        e0, q = hf_levels(hp, rate_in, n_out, slice_len, starts, pos, hf_step)
        r["hf"] = dict(cutoff=cutoff, lp=lp, norm=norm, e0=e0, q=q, step=hf_step)
    return r


def write_wav(path, rate, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(int(round(rate)))
        w.writeframes(array.array("h", [clamp16(int(v)) for v in samples]).tobytes())


def peaks128(played):
    """128 columns over the loop as played, each its largest |sample| as 0 ... 127 (the app's display)"""
    n = len(played)
    return [min(127, max(abs(v) for v in played[c * n // 128:max(c * n // 128 + 1, (c + 1) * n // 128)]) >> 8)
            for c in range(128)]


# --- the blob (Breaks.cpp loop_header), little-endian: the header, then the tables, each on 4 bytes
MAGIC = b"!LOOP"
VERSION = 2  # 1: without the leads (Breaks.cpp reads it, the leads 0)
HEADER = struct.Struct("<5sBHfHBBBBBBB3x4f12I")  # 88 bytes


def write_blob(path, r, info):
    order = len(r["coefs"][0])
    hf = r["hf"]
    q = hf["q"] if hf else []

    def i16(values):
        return b"".join(int(v).to_bytes(2, "little", signed=True) for v in values)

    tables = [bytes(r["map"]),                                       # the stored 16th of each step
              bytes(int(c) for c in r["cont"]),                      # 1: the next stored 16th goes on in the source
              i16(v for c in r["coefs"] for v in c),                 # the 8 predictors (c1 ... cN), Q12
              i16(v for h in r["hist"] for v in h),                  # the samples before each stored 16th, last first
              bytes(peaks128(r["played"])),                          # the display
              bytes(q[i] | ((q[i + 1] if i + 1 < len(q) else 0) << 4) for i in range(0, len(q), 2)),  # the highs
              bytes(r["data"]),                                      # the blocks
              info.encode() + b"\0",                                 # what made it
              bytes(r["lead"]),                                      # v2: each stored 16th's lead, blocks
              i16(v for h in r["lead_hist"] for v in h)]             # v2: the samples before each lead's start
    body = bytearray()
    offs = []
    for t in tables:
        body += b"\0" * (-(HEADER.size + len(body)) % 4)
        offs.append(HEADER.size + len(body))
        body += t
    size = HEADER.size + len(body)
    head = HEADER.pack(MAGIC, VERSION, HEADER.size, r["rate"], r["slice"], len(r["map"]), r["stored"], r["bits"],
                       order, BLOCK, block_bytes(r["bits"]), hf["step"] if hf else 0,
                       hf["cutoff"] if hf else 0.0, hf["lp"] if hf else 0.0, hf["norm"] if hf else 0.0,
                       hf["e0"] if hf else 0.0,
                       offs[0], offs[1], offs[2], offs[3], offs[4], offs[5], offs[6], len(r["data"]), offs[7], size,
                       offs[8], offs[9])
    blob = head + bytes(body)
    with open(path, "wb") as f:
        f.write(blob)
    return blob


def read_blob(blob):
    """the blob as the app reads it: (header fields, the decoded samples of the loop as played) - the check of
    write_blob() against pack()"""
    (magic, version, hsize, rate, slice_len, steps, slices, bits, order, block, bpb, hf_step, cutoff, lp, norm, e0,
     o_map, o_cont, o_coef, o_hist, o_peaks, o_hf, o_data, data_len, o_info, size, o_lead,
     o_lead_hist) = HEADER.unpack_from(blob)
    assert magic == MAGIC and version == VERSION and hsize == HEADER.size and size == len(blob) and block == BLOCK
    rd = lambda o, n: [int.from_bytes(blob[o + 2 * i:o + 2 * i + 2], "little", signed=True) for i in range(n)]
    smap = list(blob[o_map:o_map + steps])
    coefs = [tuple(rd(o_coef + 2 * order * p, order)) for p in range(8)]
    hist = [rd(o_hist + 2 * order * k, order) for k in range(slices)]
    data = blob[o_data:o_data + data_len]
    dec = []
    for k in range(slices):
        h = list(hist[k])
        for b in range(slice_len // BLOCK):
            off = (k * slice_len // BLOCK + b) * bpb
            if bits == 16:
                out = rd(o_data + off, BLOCK)
            else:
                out = decode_block(data, off, coefs, bits, h)
                h = (out[::-1] + h)[:order]
            dec.extend(out)
    # each lead: decoded from its start with its samples before as the app does, the same samples
    lead = list(blob[o_lead:o_lead + slices])
    total = slices * slice_len
    for k, l in enumerate(lead):
        if l and bits != 16:
            h = rd(o_lead_hist + 2 * order * k, order)
            p = (k * slice_len - l * BLOCK) % total
            for b in range(l):
                out = decode_block(data, ((p + b * BLOCK) // BLOCK) * bpb, coefs, bits, h)
                assert out == dec[p + b * BLOCK:p + (b + 1) * BLOCK], "lead %d: not as the 16th before decodes it" % k
                h = (out[::-1] + h)[:order]
    info = blob[o_info:blob.index(b"\0", o_info)].decode()
    return dict(rate=rate, slice=slice_len, steps=steps, slices=slices, bits=bits, order=order, hf_step=hf_step,
                info=info, lead=lead), [v for i in smap for v in dec[i * slice_len:(i + 1) * slice_len]]


def write_kernel(path):
    o = ["// break_kernel.h: the interpolation of DRUMS/Breaks, made by app/DRUMS/Breaks/break_pack.py --kernel",
         "// (do not edit; kernel_table() there): a windowed sinc, the taps of the samples i - %d ... i + %d at"
         % (KERNEL_TAPS // 2 - 1, KERNEL_TAPS // 2),
         "// t = i + p / %d, Q14; the rows of p = 0 ... %d, the row of a p above that the row of %d - p reversed"
         % (KERNEL_PHASES, KERNEL_PHASES // 2, KERNEL_PHASES),
         "#pragma once",
         "#include <stdint.h>",
         "",
         "static constexpr int32_t KERNEL_TAPS = %d;" % KERNEL_TAPS,
         "static constexpr int32_t KERNEL_PHASES = %d;" % KERNEL_PHASES,
         "static const int16_t loop_kernel[%d][%d] = {" % (KERNEL_PHASES // 2 + 1, KERNEL_TAPS)]
    o += ["    {" + ",".join(str(v) for v in row) + "}," for row in KERNEL]
    o.append("};")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(o) + "\n")
    # app/build.sh builds an app again only when its .cpp's mtime differs from its .bin's: a new header alone would
    # leave the old .bin
    cpp = os.path.join(os.path.dirname(os.path.abspath(path)), "Breaks.cpp")
    if os.path.exists(cpp):
        os.utime(cpp)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("wav", nargs="?", help="the loop, its 16ths exactly")
    ap.add_argument("--steps", type=int, help="the 16ths of the WAV")
    ap.add_argument("--rate", type=float, default=11025.0, help="the stored rate, Hz (11025)")
    ap.add_argument("--slice", type=int, help="samples a 16th (a multiple of 16), in place of --rate")
    ap.add_argument("--bits", type=int, default=3, choices=(2, 3, 4, 16))
    ap.add_argument("--order", type=int, default=4, choices=(2, 4), help="the predictor's order (4)")
    ap.add_argument("--map", help="the 16th of the source of each step as played (all, as recorded)")
    ap.add_argument("--warp", help="where the source is late against an even grid: 16th:ms,16th:ms,...")
    ap.add_argument("--hf", action="store_true", help="the highs above the ADPCM's band as noise of their level")
    ap.add_argument("--hf-step", type=int, default=1, metavar="N", help="--hf: a level for N blocks (1)")
    ap.add_argument("--pcm", help="with --bits 16: the stored samples from this file (int16 little-endian)")
    ap.add_argument("--peak", type=float, default=-1.0, metavar="DB",
                    help="the loop's peak as the app plays it, dBFS (-1): the source made louder or softer for it")
    ap.add_argument("--gain", type=float, metavar="DB", help="the source this much louder (dB), in place of --peak")
    ap.add_argument("--out", help="the blob, <name>.loop: the loop <name> of DRUMS/Breaks")
    ap.add_argument("--wav", dest="out_wav", help="the app's sound at the loop's own tempo")
    ap.add_argument("--kernel", help="write the app's interpolation (break_kernel.h)")
    a = ap.parse_args()
    if a.kernel:
        write_kernel(a.kernel)
    if not a.wav:
        if not a.kernel:
            ap.error("a WAV, or --kernel")
        return
    if not a.steps or not 1 <= a.steps <= 255:
        ap.error("--steps: the 16ths of the WAV, 1 ... 255")
    rate_in, src = read_wav(a.wav)
    slice_len = a.slice or max(BLOCK, int(round(a.rate * len(src) / rate_in / a.steps / BLOCK)) * BLOCK)
    if slice_len % BLOCK or slice_len > 65535:
        ap.error("--slice: a multiple of %d, under 65536" % BLOCK)
    if a.out:
        name = os.path.basename(a.out)
        if not name.endswith(".loop") or not 1 <= len(name) - 5 <= 9:
            ap.error("--out: <name>.loop, 1 ... 9 characters before .loop (the app's label of it and the name a patch "
                     "keeps, Breaks.cpp NAME)")
    steps_map = parse_map(a.map, a.steps)
    pcm = None
    if a.pcm:
        pcm = array.array("h", open(a.pcm, "rb").read())
        if sys.byteorder == "big":
            pcm.byteswap()
    warp = parse_warp(a.warp, a.steps) if a.warp else None

    def run(g):
        return pack([v * g for v in src], rate_in, slice_len, a.bits, steps_map, a.steps, hf=a.hf, order=a.order,
                    pcm=pcm, warp=warp, hf_step=a.hf_step)

    sound = None
    if a.gain is not None or pcm:
        gain = 10 ** ((a.gain or 0.0) / 20)
        r = run(gain)
    else:
        # the peak of the sound as the app plays it (play()): the source's peak a first guess, then once more from the
        # peak that made. ADPCM's error, the interpolation's overshoot and the noise of the highs put up to 2.5 dB on
        # a source's peak (clean-breaks' Funky Drummer, its source at 0 dBFS, 1.30 in the app: clipped); a quiet one
        # (clean-breaks' Around: -21.8 dBFS) is made as loud as the others
        target = 10 ** (a.peak / 20) * 32768
        gain = target / max(1.0, max(abs(v) for v in src))
        for _ in range(2):
            r = run(gain)
            sound = play(r)
            peak = max(abs(v) for v in sound)
            if abs(20 * math.log10(peak / target)) <= 0.2:
                break
            gain *= target / peak
        print("peak %.1f dBFS as played: the source %+.2f dB" % (20 * math.log10(peak / 32768), 20 * math.log10(gain)))
    if r["stored"] > 255:
        raise SystemExit("%d 16ths stored, at most 255" % r["stored"])
    print("%d steps, %d of the %d 16ths stored, %d samples each (%.1f Hz), %d bits: %d bytes of data, SNR %.1f dB "
          "(segmental %.1f dB)" % (len(steps_map), r["stored"], a.steps, slice_len, r["rate"], r["bits"],
                                    len(r["data"]), r["snr"], r["seg"]))
    if r["hf"]:
        hf = r["hf"]
        print("highs: %.0f Hz up, noise through a lowpass at %.0f Hz, %d bytes of levels"
              % (hf["cutoff"], hf["lp"], (len(hf["q"]) + 1) // 2))
    if a.out_wav:
        write_wav(a.out_wav, SAMPLE_RATE, sound or play(r))
    if a.out:
        info = " ".join(["break_pack.py", os.path.basename(a.wav), "--steps", str(a.steps), "--slice", str(slice_len),
                         "--bits", str(a.bits), "--order", str(a.order)]
                        + (["--map", a.map] if a.map else []) + (["--warp", a.warp] if a.warp else [])
                        + (["--hf"] if a.hf else [])
                        + (["--hf-step", str(a.hf_step)] if a.hf and a.hf_step != 1 else [])
                        + (["--pcm", os.path.basename(a.pcm)] if a.pcm else [])
                        + (["--gain", "%.2f" % (20 * math.log10(gain))] if not a.pcm else []))
        blob = write_blob(a.out, r, info)
        head, played = read_blob(blob)
        assert played == r["played"], "the blob does not decode to what pack() made"
        print("%s: %d bytes" % (a.out, len(blob)))


if __name__ == "__main__":
    main()

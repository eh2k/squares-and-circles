
// Copyright (C)2021 - Eduard Heidt
//
// Author: Eduard Heidt (eh2k@gmx.de)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
//

#include "../lib/misc/euclidean.h"
#include "../../squares-and-circles-api.h"
#include <algorithm>
#include <math.h>

// build_flags: -mfloat-abi=soft -mfpu=fpv5-d16

// This app is copiled with soft-fpu - for running on teensy3.2 & teensy 4.x

/*
https://www.nullhardware.com/blog/fixed-point-sine-and-cosine-for-embedded-systems/

Implements the 5-order polynomial approximation to sin(x).
@param i   angle (with 2^15 units/circle)
@return    16 bit fixed point Sine value (4.12) (ie: +4096 = +1 & -4096 = -1)

The result is accurate to within +- 1 count. ie: +/-2.44e-4.
*/

int16_t fpsin(int16_t i)
{
    /* Convert (signed) input to a value between 0 and 8192. (8192 is pi/2, which is the region of the curve fit). */
    /* ------------------------------------------------------------------- */
    i <<= 1;
    uint8_t c = i < 0; // set carry for output pos/neg

    if (i == (i | 0x4000)) // flip input value to corresponding value in range [0..8192)
        i = (1 << 15) - i;
    i = (i & 0x7FFF) >> 1;
    /* ------------------------------------------------------------------- */

    /* The following section implements the formula:
     = y * 2^-n * ( A1 - 2^(q-p)* y * 2^-n * y * 2^-n * [B1 - 2^-r * y * 2^-n * C1 * y]) * 2^(a-q)
    Where the constants are defined as follows:
    */
    uint32_t A1 = 3370945099UL, B1 = 2746362156UL, C1 = 292421UL;
    uint32_t n = 13, p = 32, q = 31, r = 3, a = 12;

    uint32_t y = (C1 * ((uint32_t)i)) >> n;
    y = B1 - (((uint32_t)i * y) >> r);
    y = (uint32_t)i * (y >> n);
    y = (uint32_t)i * (y >> n);
    y = A1 - (y >> (p - q));
    y = (uint32_t)i * (y >> n);
    y = (y + (1UL << (q - a - 1))) >> (q - a); // Rounding

    return c ? -y : y;
}

// Cos(x) = sin(x + pi/2)
inline int16_t fpcos(int16_t i)
{
    return fpsin((int16_t)(((uint16_t)(i)) + 8192U));
}

// https://xbm.jazzychad.net/
const uint8_t xmb_note_6x8[8] = {0xc8, 0xd8, 0xe8, 0xd8, 0xe8, 0xce, 0xcf, 0xc6};
const uint8_t xmb_rest_6x8[8] = {0xd6, 0xde, 0xd0, 0xd6, 0xde, 0xd0, 0xd0, 0xd0};

const uint8_t xmb_arrow_up_5x6[6] = {0xe4, 0xee, 0xff, 0xe4, 0xe4, 0xe4};
const uint8_t xmb_arrow_dn_5x6[6] = {0xe4, 0xe4, 0xe4, 0xf5, 0xee, 0xe4};
const uint8_t xmb_circle_7x7[7] = {0x9c, 0xa2, 0xc1, 0xc1, 0xc1, 0xa2, 0x9c};
const uint8_t xmb_filled_circle_7x7[7] = {0x9c, 0xa2, 0xdd, 0xdd, 0xdd, 0xa2, 0x9c};
const uint8_t xbm_play_11x11[] = {0x03, 0xf8, 0x0d, 0xf8, 0x31, 0xf8, 0xc1, 0xf8, 0x01, 0xfb, 0x01,
                                  0xfc, 0x01, 0xfb, 0xc1, 0xf8, 0x31, 0xf8, 0x0d, 0xf8, 0x03, 0xf8};
const uint8_t xbm_stop_7x11[] = {0x80, 0xf7, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xd5, 0xf7, 0x80};

bool playing = true;
bool pre_start = false;
uint8_t seq_pos = UINT8_MAX;
int32_t swing = 128;

static void draw_eclid_cyrcle(int cx, int cy, int div, int nr, int cr, uint8_t pattern[64], int _len, int rot,
                              const char *label, bool square)
{
    if (_len > 0 && (fpsin(INT16_MAX / _len) / div) > nr * 2)
    {
        gfx::drawCircle(cx, cy, 4096 / div);

        for (int i = 0; i < _len; i++)
        {
            int a = (INT16_MAX / _len) * i;

            if (MOD(i, 2) == 1)
                a += (-128 + swing) * (INT16_MAX / _len) / 6;

            gfx::clearCircle(cx + fpsin(a) / div, cy - fpcos(a) / div, nr);
        }
    }

    for (int i = 0; i < _len; i++)
    {
        int a = (INT16_MAX / _len) * i;

        if (MOD(i, 2) == 1)
            a += (-128 + swing) * (INT16_MAX / _len) / 6;

        int px = cx + fpsin(a) / div;
        int py = cy - fpcos(a) / div;

        if (pattern[i])
            gfx::fillRect(px - 1, py - 1, 3, 3);

        if (i == rot)
            gfx::drawRect(px - nr, py - nr, nr * 2 + 1, nr * 2 + 1);
        else
            gfx::drawCircle(px, py, nr);

        if (i == MOD(seq_pos, _len) && !pre_start)
        {
            int c = nr == 3 ? 2 : 3;
            gfx::drawRect(px - c, py - c, c * 2 + 1, c * 2 + 1);
        }
    }

    if (!(playing && pre_start && MOD(millis(), 300) > 150))
    {
        if (_len > 0 && pattern[seq_pos % _len])
        {
            if (square)
                gfx::fillRect(cx - cr, cy - cr, cr * 2 + 1, cr * 2 + 1);
            else
                gfx::fillCircle(cx, cy, cr);
            gfx::clearRect(cx - 4, cy - 2, 9, 5);
            gfx::drawStringCenter(cx + 1, cy - 2, label, 0);
            gfx::invertRect(cx - 4, cy - 2, 9, 5);
        }
        else
        {
            if (square)
                gfx::drawRect(cx - cr, cy - cr, cr * 2 + 1, cr * 2 + 1);
            else
                gfx::drawCircle(cx, cy, cr);
            gfx::drawStringCenter(cx + 1, cy - 2, label, 0);
        }
    }
}

static int32_t _len[4] = {16, 16, 16, 16};
static int32_t _hit[4] = {4, 4, 4, 4};
static int32_t _rot[4] = {0, 0, 0, 0};

static int32_t _lastLen[4] = {-1, -1, -1, -1};
static int32_t _lastHit[4] = {-1, -1, -1, -1};
static int32_t _lastRot[4] = {-1, -1, -1, -1};

static uint8_t _pattern[4][64] = {};
static uint8_t _gate[4] = {0, 0, 0, 0};
static int16_t *_out[4] = {};
// TRIG12-OR, TRIG12-AND: T1 or T2, T1 and T2 on the same step, the outputs 3 and 4 TRIGS-OR, TRIGS-AND of the
// releases before 2026-12-08 (now behind TRIG1..TRIG4: a patch of 2026-12-08 keeps its outputs). A firmware before
// 2026-11-15 has 4 CV outputs and returns nullptr for these: they write into _no_out then
static int16_t *_out_or = nullptr;
static int16_t *_out_and = nullptr;
static int16_t _no_out[FRAME_BUFFER_SIZE];

void engine::setup()
{
    // Page 1: rhythms A and B. Page 2: rhythms C and D.
    engine::addParam("#LEN", &_len[0], 0, 20);
    engine::addParam("#LEN", &_len[1], 0, 20);
    engine::addParam("#HIT", &_hit[0], 0, 16);
    engine::addParam("#HIT", &_hit[1], 0, 16);
    engine::addParam("#ROT", &_rot[0], 0, 32);
    engine::addParam("#ROT", &_rot[1], 0, 32);

    engine::addParam("\f#LEN", &_len[2], 0, 20);
    engine::addParam("#LEN", &_len[3], 0, 20);
    engine::addParam("#HIT", &_hit[2], 0, 16);
    engine::addParam("#HIT", &_hit[3], 0, 16);
    engine::addParam("#ROT", &_rot[2], 0, 32);
    engine::addParam("#ROT", &_rot[3], 0, 32);

    _out[0] = engine::outputBuffer_i16(OUT_TRIG "1");
    _out[1] = engine::outputBuffer_i16(OUT_TRIG "2");
    _out[2] = engine::outputBuffer_i16(OUT_TRIG "3");
    _out[3] = engine::outputBuffer_i16(OUT_TRIG "4");
    _out_or = engine::outputBuffer_i16(OUT_TRIG "12-OR");
    _out_and = engine::outputBuffer_i16(OUT_TRIG "12-AND");
    if (_out_or == nullptr)
        _out_or = _no_out;
    if (_out_and == nullptr)
        _out_and = _no_out;
}

constexpr uint8_t TRIG_FRAMES = 10 * SAMPLE_RATE / FRAME_BUFFER_SIZE / 1000; // 10 ms
uint8_t next_clock = 1;

static void update_seq_pattern()
{
    for (int i = 0; i < 4; i++)
    {
        if (_lastLen[i] != _len[i] || _lastHit[i] != _hit[i] || _lastRot[i] != _rot[i])
        {
            _lastLen[i] = _len[i];
            _lastHit[i] = _hit[i];
            _lastRot[i] = _rot[i];
            pre_start = false;
            make_pattern(_pattern[i], _len[i], _hit[i], _rot[i]);
        }
    }

    if (engine_sync::stepChanged())
    {
        seq_pos = engine_sync::steps();

        for (int i = 0; i < 4; i++)
            if (_len[i] > 0 && _pattern[i][seq_pos % _len[i]])
                _gate[i] = TRIG_FRAMES;
    }
}

void engine::process()
{
    if (!playing)
    {
        for (int i = 0; i < 4; i++)
            _gate[i] = 0;
        seq_pos = _len[0] - 1;
        next_clock = 1;
        pre_start = true;
        return;
    }

    update_seq_pattern();

    int32_t trig[4];
    for (int i = 0; i < 4; i++)
    {
        trig[i] = 0;
        if (_gate[i] > 0)
        {
            --_gate[i];
            trig[i] = 5 * PITCH_PER_OCTAVE; // 5V
        }
        std::fill_n(_out[i], FRAME_BUFFER_SIZE, trig[i]);
    }

    // a hit sets both gates to TRIG_FRAMES in the same frame, so T1 AND T2 is a full 10 ms trigger too
    std::fill_n(_out_or, FRAME_BUFFER_SIZE, std::max(trig[0], trig[1]));
    std::fill_n(_out_and, FRAME_BUFFER_SIZE, std::min(trig[0], trig[1]));
}

void engine::draw()
{
    char tmp[16];
    sprintf(tmp, "%02d", engine_sync::step());
    gfx::drawStringCenter(64, 12, tmp, 0);

    if (engine::isParamOnPage(&_len[2]))
    {
        draw_eclid_cyrcle(39, 34, 194, 3, 8, _pattern[2], _lastLen[2], _lastRot[2], "T3", true);
        draw_eclid_cyrcle(88, 34, 194, 3, 8, _pattern[3], _lastLen[3], _lastRot[3], "T4", false);
    }
    else
    {
        draw_eclid_cyrcle(39, 34, 194, 3, 8, _pattern[0], _lastLen[0], _lastRot[0], "T1", true);
        draw_eclid_cyrcle(88, 34, 194, 3, 8, _pattern[1], _lastLen[1], _lastRot[1], "T2", false);
    }
}

void engine::screensaver()
{
    gfx::clearRect(0, 0, 128, 64);
    draw_eclid_cyrcle(19, 19, 256, 2, 7, _pattern[0], _lastLen[0], _lastRot[0], "T1", true);
    draw_eclid_cyrcle(49, 44, 256, 2, 7, _pattern[1], _lastLen[1], _lastRot[1], "T2", false);
    draw_eclid_cyrcle(78, 19, 256, 2, 7, _pattern[2], _lastLen[2], _lastRot[2], "T3", true);
    draw_eclid_cyrcle(108, 44, 256, 2, 7, _pattern[3], _lastLen[3], _lastRot[3], "T4", false);
}

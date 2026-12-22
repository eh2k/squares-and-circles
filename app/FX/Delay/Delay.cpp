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

#include "../../squares-and-circles-api.h"

ENGINE_INSERT_FX(); // offered as INSERT-FX of a track (the I/O page)
#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>

#define clamp(value, min, max)             \
    (value > max ? max : value < min ? min \
                                     : value)

int32_t time_steps = 16;
float raw = 1.f;
float time = 0.5f;
float color = 0.5f;
float level = 0.5f;
float pan = 0.5f;

constexpr static int delay_len = 48000; // 1s

// both lines in one ring, written downwards: DELAY samples ago is at write_pos + DELAY. Allocated: the rest of the state
// stays in the fast RAM (the DSM has the 192 KB in its SDRAM)
struct Echo
{
    int16_t l, r;
};
static Echo *line = nullptr;
static int write_pos = 0;

// stmlib::OnePole, which can not be copied, with its state apart: L and R share the coefficients
struct Filter
{
    float g, gi;

    void set_f(float f)
    {
        g = stmlib::OnePole::tan<stmlib::FREQUENCY_DIRTY>(f);
        gi = 1.0f / (1.0f + g);
    }

    inline float lowpass(float in, float &state) const
    {
        const float lp = (g * in + state) * gi;
        state = g * (in - lp) + lp;
        return lp;
    }
};
static Filter filterLP, filterHP;
static float lp_state[2], hp_state[2];

static inline int16_t to_line(const float sample)
{
    return stmlib::Clip16(static_cast<int32_t>(sample * 32768.0f));
}

char time_info[64] = "Time";

void engine::setup()
{
    line = (Echo *)calloc(delay_len, sizeof(Echo));

    engine::addParam("D/W", &raw);
    engine::addParam(time_info, &time_steps, 1, 128);
    engine::addParam("Feedb", &level);
    engine::addParam("Color", &color);
    engine::addParam("Pan", &pan);
}

float delay = 0;
float t_32 = 0;


void calc_t_step32()
{
    uint32_t clk_bpm = engine_sync::clk_bpm();// / 100;
    if (clk_bpm > 0)
    {
        uint32_t bpm = clk_bpm;
        auto t_per_beat = 6000.f / bpm; // * machine::SAMPLE_RATE
        t_32 = t_per_beat / 32;
    }
    else
    {
        t_32 = 1.f / 128.f;
    }
}

void sync_params()
{
    calc_t_step32();
    time = time_steps * t_32;

    static float color_set = -1.f;
    if (color == color_set)
        return;
    color_set = color;

    float colorFreq = powf(100.f, 2.f * color - 1.f);
    float lowpassFreq = clamp(20000.f * colorFreq, 20.f, 20000.f) / SAMPLE_RATE;
    float highpassFreq = clamp(20.f * colorFreq, 20.f, 20000.f) / SAMPLE_RATE;

    filterLP.set_f(lowpassFreq);
    filterHP.set_f(highpassFreq);
}

void engine::process()
{
    sync_params();

    int n = time / t_32;
    float d = n * t_32 * SAMPLE_RATE;
    if (d > delay_len - 1) // the line holds 1 s: clocked times above it (t > 64 at 120 BPM) wrapped around
        d = delay_len - 1;

    if (fabsf(d - delay) > SAMPLE_RATE / 10)
        delay = d;
    else
        ONE_POLE(delay, d, 0.01f);

    auto inputL = engine::inputBuffer<0>();
    auto inputR = engine::inputBuffer<1>();
    auto outputL = engine::outputBuffer<0>();
    auto outputR = engine::outputBuffer<1>();

    if (line == nullptr) // no RAM: dry
    {
        memcpy(outputL, inputL, FRAME_BUFFER_SIZE * sizeof(float));
        memcpy(outputR, inputR, FRAME_BUFFER_SIZE * sizeof(float));
        return;
    }

    // on copies: the compiler has to load and store globals around every write to the line or the outputs
    const Filter lp = filterLP, hp = filterHP;
    float lpL = lp_state[0], lpR = lp_state[1], hpL = hp_state[0], hpR = hp_state[1];
    const float wet = raw, feedback = level, gainL = 0 + pan, gainR = 1 - pan;
    const int offset = (int)delay;

    for (int i = 0; i < FRAME_BUFFER_SIZE;)
    {
        // up to the end of the frame or of the ring, for the writes and the reads
        int read_pos = write_pos + offset;
        if (read_pos >= delay_len)
            read_pos -= delay_len;
        const int end = i + std::min(FRAME_BUFFER_SIZE - i, std::min(write_pos, read_pos) + 1);
        const Echo *rd = &line[read_pos];
        Echo *wr = &line[write_pos];
        write_pos -= end - i;
        if (write_pos < 0)
            write_pos += delay_len;

        for (; i < end; i++)
        {
            const Echo echo = *rd--;
            const float readL = echo.l / 32768.0f;
            const float readR = echo.r / 32768.0f;
            const float dryL = inputL[i];
            const float dryR = inputR[i];

            float inL = lp.lowpass(dryL, lpL);
            inL -= hp.lowpass(inL, hpL);
            float inR = lp.lowpass(dryR, lpR);
            inR -= hp.lowpass(inR, hpR);

            *wr-- = {to_line((readR + inL * gainL * 2) * feedback), to_line((readL + inR * gainR * 2) * feedback)};

            outputL[i] = wet * (readL + dryL) + (1 - wet) * dryL;
            outputR[i] = wet * (readR + dryR) + (1 - wet) * dryR;
        }
    }

    lp_state[0] = lpL;
    lp_state[1] = lpR;
    hp_state[0] = hpL;
    hp_state[1] = hpR;
}

void engine::draw()
{
    if (engine_sync::clk_bpm() > 0)
    {
        sprintf(time_info, time * SAMPLE_RATE > delay_len - 1 ? ">t=%d 1s" : ">t=%d", time_steps);
    }
    else
        sprintf(time_info, ">T:%d ms", (int)(time * 1000));
}

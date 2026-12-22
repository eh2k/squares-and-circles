// Copyright (C)2022 - Eduard Heidt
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

#include "soundpipe/revsc.c"

static sp_data sp_data_ = {};
static sp_revsc sp_revsc_ = {};
static constexpr int MEM_SIZE = 107440; // sp_revsc_.aux.size, allocated: the rest of the state stays in the fast RAM

static float raw = 1.f;

// The tail adds up: with a steady input it reaches ~1/(1 - feedback^2) of its energy, +12 dB at soundpipe's default
// 0.97, and peaks over 3. Csound's manual: 0.6 is a small room, 0.8 a small hall, 0.9 a large hall. What still goes
// over (long feedback, dense input) runs into a soft knee above 0.8 instead of the DAC's hard clipping.
static inline float soft_knee(float x)
{
    constexpr float knee = 0.8f;
    const float a = fabsf(x);
    if (a <= knee)
        return x;
    const float y = knee + (1.f - knee) * tanhf((a - knee) / (1.f - knee));
    return x < 0 ? -y : y;
}

static constexpr int N = FRAME_BUFFER_SIZE;
static constexpr int LINES = 8;

// The frame's samples of delay line n into OUT: the reading half of sp_revsc_compute(), the write position moved on
static void read_line(sp_revsc *p, int n, float *out)
{
    sp_revsc_dl *lp = &p->delayLines[n];
    const float *buf = lp->buf;
    const int size = lp->bufferSize;

    for (int i = 0; i < N;)
    {
        // up to the end of the frame or of the random line segment
        const int end = std::min(N, i + std::max(1, lp->randLine_cnt));
        const int inc = lp->readPosFrac_inc;
        int pos = lp->readPos;
        int pos_frac = lp->readPosFrac;

        lp->randLine_cnt -= end - i;
        lp->writePos += end - i;
        if (lp->writePos >= size)
            lp->writePos -= size;

        for (; i < end; i++)
        {
            pos += pos_frac >> DELAYPOS_SHIFT;
            pos_frac &= DELAYPOS_MASK;
            if (pos >= size)
                pos -= size;

            const float frac = (float)pos_frac * (1.0f / (float)DELAYPOS_SCALE);
            float a2 = (frac * frac - 1.0f) * (1.0f / 6.0f);
            float a1 = (frac + 1.0f) * 0.5f;
            float am1 = a1 - 1.0f;
            float a0 = 3.0f * a2;
            a1 -= a0;
            am1 -= a2;
            a0 -= frac;

            float vm1, v0, v1, v2;
            if (pos > 0 && pos < size - 2)
            {
                vm1 = buf[pos - 1];
                v0 = buf[pos];
                v1 = buf[pos + 1];
                v2 = buf[pos + 2];
            }
            else
            {
                vm1 = buf[pos > 0 ? pos - 1 : size - 1];
                v0 = buf[pos];
                v1 = buf[(pos + 1) % size];
                v2 = buf[(pos + 2) % size];
            }
            out[i] = (am1 * vm1 + a0 * v0 + a1 * v1 + a2 * v2) * frac + v0;
            pos_frac += inc;
        }

        lp->readPos = pos;
        lp->readPosFrac = pos_frac;
        if (lp->randLine_cnt <= 0)
            next_random_lineseg(p, lp, n);
    }
}

// The frame into the line at POS, where the write position was before read_line(), in one go: on the DSM the lines are
// in the SDRAM, where Costello's eight writes a sample, each to another line, went out one by one. Fetching the
// lines into the cache first (they are not allocated by a write) cost more than it saved: 26.0k cycles, 23.6k without
static void write_line(sp_revsc_dl *lp, int pos, const float *in)
{
    const int n = std::min(N, lp->bufferSize - pos);
    memcpy(&lp->buf[pos], in, n * sizeof(float));
    memcpy(&lp->buf[0], in + n, (N - n) * sizeof(float));
}

// sp_revsc_compute() for a frame, line by line instead of sample by sample. The lines are over 1900 samples long, and
// a sample is read at least 16 before it is written over: the whole frame can be read before any of it is written
static void compute(sp_revsc *p, const float *in_l, const float *in_r, float *out_l, float *out_r)
{
    if (p->lpfreq != p->prv_LPFreq)
    {
        p->prv_LPFreq = p->lpfreq;
        const float d = 2.0f - cosf(p->prv_LPFreq * (2 * M_PI) / p->sampleRate);
        p->dampFact = d - sqrtf(d * d - 1.0f);
    }

    float x[LINES][N];
    float state[LINES];
    int pos[LINES];
    for (int n = 0; n < LINES; n++)
    {
        pos[n] = p->delayLines[n].writePos;
        state[n] = p->delayLines[n].filterState;
        read_line(p, n, x[n]);
    }

    const float feedback = p->feedback;
    const float damp = p->dampFact;
    for (int i = 0; i < N; i++)
    {
        float in[2];
        float sum = 0;
        for (int n = 0; n < LINES; n++)
            sum += state[n];
        sum *= jpScale;
        in[0] = sum + in_l[i];
        in[1] = sum + in_r[i];

        float out[2] = {};
#pragma GCC unroll 8
        for (int n = 0; n < LINES; n++)
        {
            const float v = x[n][i] * feedback;
            x[n][i] = in[n & 1] - state[n];
            state[n] = (state[n] - v) * damp + v;
            out[n & 1] += state[n];
        }
        out_l[i] = out[0] * outputGain;
        out_r[i] = out[1] * outputGain;
    }

    for (int n = 0; n < LINES; n++)
    {
        p->delayLines[n].filterState = state[n];
        write_line(&p->delayLines[n], pos[n], x[n]);
    }
}

void engine::setup()
{
    sp_data_.sr = SAMPLE_RATE;
    sp_data_.aux.ptr = malloc(MEM_SIZE);
    sp_data_.aux.size = sp_data_.aux.ptr != nullptr ? MEM_SIZE : 0;
    sp_revsc_init(&sp_data_, &sp_revsc_);

    sp_revsc_.feedback = 0.85f;
    sp_revsc_.lpfreq = 10000;

    engine::addParam("D/W", &raw);
    engine::addParam("Feedback", &sp_revsc_.feedback);
    engine::addParam("LpFreq", &sp_revsc_.lpfreq, 0, (SAMPLE_RATE / 2));
}

void engine::process()
{
    auto inputL = engine::inputBuffer<0>();
    auto inputR = engine::inputBuffer<1>();
    auto outputL = engine::outputBuffer<0>();
    auto outputR = engine::outputBuffer<1>();

    if (sp_revsc_.aux.ptr == nullptr) // no RAM: dry
    {
        memcpy(outputL, inputL, N * sizeof(float));
        memcpy(outputR, inputR, N * sizeof(float));
        return;
    }

    float wetL[N], wetR[N];
    compute(&sp_revsc_, inputL, inputR, wetL, wetR);

    for (int i = 0; i < N; ++i)
    {
        outputL[i] = soft_knee(raw * wetL[i] + (1 - raw) * inputL[i]);
        outputR[i] = soft_knee(raw * wetR[i] + (1 - raw) * inputR[i]);
    }
}

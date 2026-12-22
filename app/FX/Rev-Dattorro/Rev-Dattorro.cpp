#include "../../squares-and-circles-api.h"

ENGINE_INSERT_FX(); // offered as INSERT-FX of a track (the I/O page)

// Jon Dattorro's plate reverb, the signal flow of dattorro_rev() in Faust's reverbs.lib (MIT-style STK-4.3 license, by
// Jakob Zerbian; lib/faust/rev_dattorro.dsp). Computed stage by stage over the frame instead of Faust's one loop over
// 13 delay lines: each line is exactly as long as its delay, so the sample read and the one written over it share an
// address. On the DSM the lines are in the SDRAM, cached without write-allocate: Faust's lines (powers of 2, written
// away from where they are read) sent every single write out to it: 7 cycles per instruction. No delay is shorter than
// a frame, so a stage may read a line for the whole frame before a later one writes it.

static constexpr int N = FRAME_BUFFER_SIZE;

struct Line
{
    float *buf;
    int len; // the delay in samples, >= N
    int pos;

    // f(i, x) for every sample of the frame, x the line at its place: the sample len ago, to be overwritten
    template <typename F>
    inline __attribute__((always_inline)) void run(F f)
    {
        int p = pos;
        for (int i = 0; i < N;)
        {
            const int end = std::min(N, i + len - p);
            float *x = buf + p - i;
            for (int k = i; k < end; k++)
                f(k, x[k]);
            p += end - i;
            i = end;
            if (p == len)
                p = 0;
        }
        pos = p;
    }

    // the same without moving on: the line is read now and written by a later stage
    template <typename F>
    inline __attribute__((always_inline)) void peek(F f)
    {
        const int p = pos;
        run(f);
        pos = p;
    }
};

// Faust's allpasses hold the sample they read for one more: their lines are the delay of the .dsp + 1
enum
{
    PRE,
    DIFF1,
    DIFF2,
    DIFF3,
    DIFF4,
    L_AP1, // the two halves of the tank: allpass, delay (+ damping), allpass, delay
    L_DLY1,
    L_AP2,
    L_DLY2,
    R_AP1,
    R_DLY1,
    R_AP2,
    R_DLY2,
    LINES
};
static constexpr int LEN[LINES] = {24,   142 + 1, 107 + 1,  379 + 1, 277 + 1, 908 + 1, 4217,
                                   2656 + 1, 2656, 672 + 1, 4453,    1800 + 1, 1800};

static constexpr int samples(int from, int to)
{
    return from == to ? 0 : LEN[from] + samples(from + 1, to);
}

static_assert(LEN[PRE] >= N, "a line shorter than a frame");

static float input_lines[samples(PRE, L_AP1)]; // 4 KB, with the engine's state in the fast RAM
static Line lines[LINES];                      // the tank's in one block of setup(), 75 KB

// a parameter smoothed as by Faust's si.smoo, ~23 ms
struct Smooth
{
    float param;
    float value;
    inline void run(float *out)
    {
        constexpr float a = 44.0999985f / SAMPLE_RATE;
        constexpr float b = 1.0f - a;
        const float target = a * param;
        float v = value;
        for (int i = 0; i < N; i++)
            out[i] = v = target + b * v;
        value = v;
    }
};

static Smooth dry_wet, decay, damp, bandwidth, tank_diff, input_diff;

static float band1, band2;     // the input's lowpass, its last two samples
static float damp_l, damp_r;   // the tank's lowpasses
static float wet_l, wet_r;     // the last sample of each output: what the other half of the tank gets

void engine::setup()
{
    int total = samples(L_AP1, LINES);
    float *tank = (float *)calloc(total, sizeof(float));
    if (tank != nullptr)
    {
        float *p = input_lines;
        for (int i = 0; i < LINES; i++)
        {
            if (i == L_AP1)
                p = tank;
            lines[i] = {p, LEN[i], 0};
            p += LEN[i];
        }
    }

    for (Smooth *s : {&dry_wet, &decay, &damp, &bandwidth, &tank_diff, &input_diff})
        s->param = 0.5f;

    engine::addParam("D/W", &dry_wet.param, 0.0f, 1.0f);
    engine::addParam("Decay", &decay.param, 0.0f, 1.0f);
    engine::addParam("Damp", &damp.param, 0.0f, 1.0f);
    engine::addParam("BW", &bandwidth.param, 0.0f, 1.0f);
    engine::addParam("DDiff", &tank_diff.param, 0.01f, 0.99f);
    engine::addParam("IDiff", &input_diff.param, 0.01f, 0.99f);
}

// one half of the tank: x (the other half's output, a sample late) into the lines from FIRST on
static inline __attribute__((always_inline)) void tank_half(int first, float *x, float &lowpass, const float *g,
                                                             const float *dmp, const float *dec)
{
    lines[first].run([&](int i, float &z) {
        const float d = z;
        const float t = g[i] * d + x[i];
        z = t;
        x[i] = d - g[i] * t;
    });
    float lp = lowpass;
    lines[first + 1].run([&](int i, float &z) {
        lp = dmp[i] * lp + (1.0f - dmp[i]) * z;
        z = x[i];
        x[i] = lp * dec[i];
    });
    lowpass = lp;
    lines[first + 2].run([&](int i, float &z) {
        const float d = z;
        const float t = x[i] - g[i] * d;
        z = t;
        x[i] = g[i] * t + d;
    });
    lines[first + 3].run([&](int i, float &z) { z = x[i]; });
}

void engine::process()
{
    const float *in_l = engine::inputBuffer<0>();
    const float *in_r = engine::inputBuffer<1>();
    float *out_l = engine::outputBuffer<0>();
    float *out_r = engine::outputBuffer<1>();

    if (lines[0].buf == nullptr) // no RAM for the tank
    {
        memcpy(out_l, in_l, N * sizeof(float));
        memcpy(out_r, in_r, N * sizeof(float));
        return;
    }

    float x[N], g[N], dmp[N], dec[N], l[N + 1], r[N + 1];

    // the input: predelay, lowpass, four allpasses
    bandwidth.run(g);
    float b1 = band1, b2 = band2;
    lines[PRE].run([&](int i, float &z) {
        const float b = (1.0f - g[i]) * b2 + 0.5f * (g[i] * z);
        z = in_l[i] + in_r[i];
        b2 = b1;
        b1 = b;
        x[i] = b;
    });
    band1 = b1;
    band2 = b2;

    input_diff.run(g);
    for (int n = DIFF1; n <= DIFF4; n++)
        lines[n].run([&](int i, float &z) {
            const float d = z;
            const float t = x[i] - g[i] * d;
            z = t;
            x[i] = g[i] * t + d;
        });

    // the outputs: the ends of the two halves, read before the halves below write them
    decay.run(dec);
    l[0] = wet_l;
    r[0] = wet_r;
    lines[L_DLY2].peek([&](int i, float &z) { l[i + 1] = x[i] + dec[i] * z; });
    lines[R_DLY2].peek([&](int i, float &z) { r[i + 1] = x[i] + dec[i] * z; });
    wet_l = l[N];
    wet_r = r[N];

    dry_wet.run(g);
    for (int i = 0; i < N; i++)
    {
        const float dry = 1.0f - g[i];
        const float a = in_l[i], b = in_r[i]; // the outputs may be the inputs' buffers
        out_l[i] = l[i + 1] * g[i] + a * dry;
        out_r[i] = r[i + 1] * g[i] + b * dry;
    }

    tank_diff.run(g);
    damp.run(dmp);
    tank_half(L_AP1, r, damp_l, g, dmp, dec);
    tank_half(R_AP1, l, damp_r, g, dmp, dec);
}

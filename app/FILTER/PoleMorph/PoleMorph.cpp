// PoleMorph: a morphing pole/zero filter for squares-and-circles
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

// A cascade of six 2-pole/2-zero sections (12 poles) whose poles and zeros glide between the frames of a model, in
// the manner of the morphing filters of the 1990s samplers. Each section is a TPT state-variable filter (Simper's
// form: stable under fast modulation) whose outputs are mixed into an arbitrary second-order numerator:
//   H(s) = (m0 s^2 + m1 s + m2) / (s^2 + k s + 1),  s normalized to the section's pole frequency (bilinear)
// A frame gives each section its pole (frequency, Q) and its zeros by a type (LP, HP, BP, a bell's gain, a notch's
// frequency, flat). Morph interpolates frequency and Q in log space; zeros of the same type glide by their
// parameter, zeros of different types by their numerator coefficients (LP -> HP passes a notch that sweeps down).
// Freq shifts all frequencies of the frames, Reso scales all Qs. Each section is normalized to unity passband with
// its peak held below kPeakSec, the cascade's peak below kPeakAll (evaluated at the pole frequencies), so that the
// level stays usable whatever the frames and knobs do.

#include "../../squares-and-circles-api.h"

ENGINE_INSERT_FX(); // works on the audio alone: offered as INSERT-FX of a track

namespace
{
    constexpr int kSections = 6;
    constexpr int kMaxFrames = 5;
    constexpr float kPeakSec = 8.f; // +18 dB, a section's resonance at most
    constexpr float kPeakAll = 4.f; // +12 dB, the cascade's at most

    enum : uint8_t
    {
        LP, // zeros at Nyquist
        HP, // zeros at DC
        BP, // one at DC, one at Nyquist
        PK, // bell at the pole frequency, z: gain (linear)
        NT, // zeros on the unit circle at z Hz (shifted by Freq like the poles)
        FL, // zeros on the poles: the section passes the signal as it is
    };

    struct Sec
    {
        float f, q;   // pole: frequency (Hz), Q
        uint8_t type; // zeros
        float z;      // PK gain, NT frequency
    };

    struct Model
    {
        const char *name;
        uint8_t frames;
        Sec s[kMaxFrames][kSections];
    };

#define _FL {1000.f, .7f, FL, 0.f}

    // Vowel formants F1..F3 (Hz) of adult male speakers after Peterson & Barney (1952), bandwidths 80, 100, 140 Hz
#define _VOWEL(f1, f2, f3)                                                                                             \
    {{f1, f1 / 80.f, PK, 8.f}, {f2, f2 / 100.f, PK, 6.3f}, {f3, f3 / 140.f, PK, 5.f}, {3400.f, 12.f, PK, 3.2f},        \
     {4800.f, .6f, LP, 0.f}, _FL}

    const Model kModels[] = {
        {"Vowels",
         5,
         {
             _VOWEL(730.f, 1090.f, 2440.f), // A  (father)
             _VOWEL(530.f, 1840.f, 2480.f), // E  (bed)
             _VOWEL(270.f, 2290.f, 3010.f), // I  (beet)
             _VOWEL(570.f, 840.f, 2410.f),  // O  (bought)
             _VOWEL(300.f, 870.f, 2240.f),  // U  (boot)
         }},
        // 8-pole Butterworth lowpass to highpass: the zeros leave Nyquist as a notch that sweeps down through the
        // poles (a band reject halfway) to DC
        {"LP>HP",
         2,
         {
             {{1000.f, .510f, LP, 0.f}, {1000.f, .601f, LP, 0.f}, {1000.f, .900f, LP, 0.f}, {1000.f, 2.563f, LP, 0.f}, _FL, _FL},
             {{1000.f, .510f, HP, 0.f}, {1000.f, .601f, HP, 0.f}, {1000.f, .900f, HP, 0.f}, {1000.f, 2.563f, HP, 0.f}, _FL, _FL},
         }},
        // six notches that sweep up and spread apart
        {"Phaser",
         2,
         {
             {{120.f, 1.2f, NT, 120.f}, {192.f, 1.2f, NT, 192.f}, {307.f, 1.2f, NT, 307.f}, {492.f, 1.2f, NT, 492.f}, {786.f, 1.2f, NT, 786.f}, {1258.f, 1.2f, NT, 1258.f}},
             {{700.f, 1.2f, NT, 700.f}, {1260.f, 1.2f, NT, 1260.f}, {2270.f, 1.2f, NT, 2270.f}, {4080.f, 1.2f, NT, 4080.f}, {7350.f, 1.2f, NT, 7350.f}, {13200.f, 1.2f, NT, 13200.f}},
         }},
        // two resonances that cross each other, the upper one falling; where they meet, broader and lower, so that
        // their sum doesn't pull the level down
        {"Cross",
         3,
         {
             {{250.f, 6.f, PK, 6.f}, {3000.f, 8.f, PK, 6.f}, {7000.f, .7f, LP, 0.f}, {50.f, .7f, HP, 0.f}, _FL, _FL},
             {{866.f, 3.f, PK, 2.2f}, {866.f, 3.f, PK, 2.2f}, {7000.f, .7f, LP, 0.f}, {50.f, .7f, HP, 0.f}, _FL, _FL},
             {{3000.f, 8.f, PK, 6.f}, {250.f, 6.f, PK, 6.f}, {7000.f, .7f, LP, 0.f}, {50.f, .7f, HP, 0.f}, _FL, _FL},
         }},
        // harmonic comb (220 Hz and its overtones) to the inharmonic modes of a free bar
        {"Metal",
         2,
         {
             {{220.f, 25.f, PK, 7.f}, {440.f, 25.f, PK, 7.f}, {660.f, 25.f, PK, 7.f}, {880.f, 25.f, PK, 7.f}, {1100.f, 25.f, PK, 7.f}, {1320.f, 25.f, PK, 7.f}},
             {{220.f, 25.f, PK, 7.f}, {606.f, 25.f, PK, 7.f}, {1189.f, 25.f, PK, 7.f}, {1965.f, 25.f, PK, 7.f}, {2935.f, 25.f, PK, 7.f}, {4101.f, 25.f, PK, 7.f}},
         }},
        // three resonant peaks that turn into notches
        {"Pk>Ntch",
         2,
         {
             {{400.f, 5.f, PK, 7.f}, {1200.f, 5.f, PK, 7.f}, {3000.f, 5.f, PK, 7.f}, _FL, _FL, _FL},
             {{400.f, 5.f, NT, 400.f}, {1200.f, 5.f, NT, 1200.f}, {3000.f, 5.f, NT, 3000.f}, _FL, _FL, _FL},
         }},
    };

    const char *kModelNames[LEN_OF(kModels)];

    struct Coef // a section's SVF and output mix: y = c0 v0 + c1 v1 + c2 v2
    {
        float a1, a2, a3, c0, c1, c2;
    };

    struct Shape // a section's analog prototype, normalized (for the overall gain and the display)
    {
        float g, k, m0, m1, m2;
    };

    struct State
    {
        float ic1, ic2;
    };

    int32_t _model = 0;
    float _morph = 0.f;
    float _freq = 0.f; // octaves
    float _reso = .5f;
    float _drive = 0.f;
    float _mix = 1.f;

    Coef _cur[kSections];
    Coef _target[kSections];
    Shape _shape[kSections];
    State _st[2][kSections];
    float _gain = 1.f, _gain_target = 1.f;
    float _last[4] = {-1.f, -1.f, -1.f, -1.f}; // model, morph, freq, reso of the design
    bool _first = true;

    // the response's place on the display: between the fields of the left column (x 0 ... 19) and the right one
    // (x 107 ... 127), under the model's name, over the morph slider
    constexpr int kCurveX0 = 23, kCurveW = 82;
    constexpr int kCurveY0 = 19, kCurveH = 31;
    float _tanx[kCurveW]; // tan(pi f / fs) of the response's columns, 20 Hz ... 20 kHz

    inline float lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    inline float clampf(float x, float lo, float hi)
    {
        return x < lo ? lo : x > hi ? hi : x;
    }

    inline float tan_of(float f)
    {
        return tanf((float)M_PI * clampf(f, 16.f, .46f * SAMPLE_RATE) / SAMPLE_RATE);
    }

    // tanh-like, 1 at |x| >= 3
    inline float sat(float x)
    {
        if (x > 3.f)
            return 1.f;
        if (x < -3.f)
            return -1.f;
        const float x2 = x * x;
        return x * (27.f + x2) / (27.f + 9.f * x2);
    }

    // linear up to 0.7, then a soft knee to 1.0
    inline float limit(float x)
    {
        if (x > .7f)
            return .7f + .3f * sat((x - .7f) * (1.f / .3f));
        if (x < -.7f)
            return -.7f + .3f * sat((x + .7f) * (1.f / .3f));
        return x;
    }

    // the numerator of a section of zeros TYPE (parameter Z) for a pole at tan G, damping K
    inline void numerator(uint8_t type, float z, float g, float k, float fmul, float *m)
    {
        switch (type)
        {
        case LP:
            m[0] = 0.f, m[1] = 0.f, m[2] = 1.f;
            break;
        case HP:
            m[0] = 1.f, m[1] = 0.f, m[2] = 0.f;
            break;
        case BP:
            m[0] = 0.f, m[1] = 1.f, m[2] = 0.f;
            break;
        case PK:
            m[0] = 1.f, m[1] = z * k, m[2] = 1.f;
            break;
        case NT:
        {
            const float w = tan_of(z * fmul) / g;
            m[0] = 1.f, m[1] = 0.f, m[2] = w * w;
            break;
        }
        default: // FL
            m[0] = 1.f, m[1] = k, m[2] = 1.f;
            break;
        }
    }

    // |H(jx)|^2 of a section, x the analog frequency normalized to its pole. Above the pole numerator and denominator
    // divided by x^2, so that both stay bounded: in a product of sections -ffast-math reassociates the quotients into
    // one of the products (one division), whose x^4 terms would overflow (inf / inf, NaN) for x ~ 50 already
    inline float mag2(const Shape &s, float x)
    {
        float nr, ni, dr, di;
        if (x <= 1.f)
        {
            const float x2 = x * x;
            nr = s.m2 - s.m0 * x2, ni = s.m1 * x;
            dr = 1.f - x2, di = s.k * x;
        }
        else
        {
            const float u = 1.f / x, u2 = u * u;
            nr = s.m2 * u2 - s.m0, ni = s.m1 * u;
            dr = u2 - 1.f, di = s.k * u;
        }
        return (nr * nr + ni * ni) / (dr * dr + di * di + 1e-12f);
    }

    // the sections of a model at a morph position (their analog prototypes, normalized) and the cascade's gain
    float shapes(int model, float morph, float shift, float reso_mul, Shape *sh)
    {
        const Model &md = kModels[model];
        const float x = clampf(morph, 0.f, 1.f) * (md.frames - 1);
        int i = (int)x;
        if (i > md.frames - 2)
            i = md.frames - 2;
        const float t = x - i;
        const float fmul = exp2f(shift);

        for (int s = 0; s < kSections; s++)
        {
            const Sec &A = md.s[i][s], &B = md.s[i + 1][s];
            const float f = exp2f(lerp(log2f(A.f), log2f(B.f), t)) * fmul;
            const float q = clampf(exp2f(lerp(log2f(A.q), log2f(B.q), t)) * reso_mul, .2f, 60.f);
            const float g = tan_of(f);
            const float k = 1.f / q;

            float m[3];
            if (A.type == B.type)
            {
                const float z = (A.type == PK || A.type == NT) ? exp2f(lerp(log2f(A.z), log2f(B.z), t)) : 0.f;
                numerator(A.type, z, g, k, fmul, m);
            }
            else
            {
                float ma[3], mb[3];
                numerator(A.type, A.z, g, k, fmul, ma);
                numerator(B.type, B.z, g, k, fmul, mb);
                for (int j = 0; j < 3; j++)
                    m[j] = lerp(ma[j], mb[j], t);
            }

            // unity passband (DC or Nyquist), the resonance below kPeakSec
            const float g0 = fabsf(m[2]), gn = fabsf(m[0]);
            const float gp = q * sqrtf((m[2] - m[0]) * (m[2] - m[0]) + m[1] * m[1]);
            float n = fmaxf(fmaxf(g0, gn), gp * (1.f / kPeakSec));
            n = 1.f / fmaxf(n, 1e-4f);
            for (int j = 0; j < 3; j++)
                m[j] *= n;

            sh[s] = {g, k, m[0], m[1], m[2]};
        }

        // the cascade's peak, looked for at the pole frequencies
        float peak2 = 1.f;
        for (int p = 0; p < kSections; p++)
        {
            float h2 = 1.f;
            for (int s = 0; s < kSections; s++)
                h2 *= mag2(sh[s], sh[p].g / sh[s].g);
            peak2 = fmaxf(peak2, h2);
        }
        return fminf(1.f, kPeakAll / sqrtf(peak2));
    }

    // the filter of these parameters: its sections' coefficients (_target), the display's shape (_shape), the gain
    void design(int model, float morph, float shift, float reso_mul)
    {
        _gain_target = shapes(model, morph, shift, reso_mul, _shape);
        for (int s = 0; s < kSections; s++)
        {
            const Shape &h = _shape[s];
            const float a1 = 1.f / (1.f + h.g * (h.g + h.k));
            const float a2 = h.g * a1;
            const float a3 = h.g * a2;
            _target[s] = {a1, a2, a3, h.m0, h.m1 - h.m0 * h.k, h.m2 - h.m0};
        }
    }
} // namespace

void engine::setup()
{
    for (size_t i = 0; i < LEN_OF(kModels); i++)
        kModelNames[i] = kModels[i].name;

    // numeric fields as SEQ/EuclidRythm's, in the left column (left encoder: Mix, Freq, Drive) and the right one
    // (right encoder: Type, Reso, Morph); the response between them. The floats show 000 ... 127 of their range
    // (Freq 064: no shift), Type the model's number, its name above the response
    engine::addParam("#MIX", &_mix);
    engine::addParam("#TYPE", &_model, 0, LEN_OF(kModels) - 1, kModelNames);
    engine::addParam("#FREQ", &_freq, -4.f, 4.f);
    engine::addParam("#RESO", &_reso);
    engine::addParam("#DRV", &_drive);
    engine::addParam("#MRPH", &_morph);

    for (int i = 0; i < kCurveW; i++) // 20 Hz * 2^(log2(1000) i / (w - 1)): 20 Hz ... 20 kHz
        _tanx[i] = tan_of(20.f * exp2f(i * (9.9658f / (kCurveW - 1))));
}

void engine::process()
{
    const float *in[2] = {engine::inputBuffer<0>(), engine::inputBuffer<1>()};
    float *out[2] = {engine::outputBuffer<0>(), engine::outputBuffer<1>()};

    const int model = _model < 0 ? 0 : _model >= (int)LEN_OF(kModels) ? (int)LEN_OF(kModels) - 1 : _model;
    const float reso_mul = exp2f((clampf(_reso, 0.f, 1.f) * 2.f - 1.f) * 2.f); // Q x 1/4 ... 4

    // a new design only when its parameters changed (modulated: every frame)
    if (_first || model != _last[0] || _morph != _last[1] || _freq != _last[2] || _reso != _last[3])
    {
        design(model, _morph, _freq, reso_mul);
        _last[0] = model, _last[1] = _morph, _last[2] = _freq, _last[3] = _reso;
        if (_first)
        {
            for (int s = 0; s < kSections; s++)
                _cur[s] = _target[s];
            _gain = _gain_target;
            _first = false;
        }
    }

    // the input, driven: up to +24 dB into a soft saturation, faded in over the first quarter of Drive
    const float drive = clampf(_drive, 0.f, 1.f);
    const float gin = exp2f(drive * 4.f);
    const float dsat = fminf(1.f, drive * 4.f);
    const float mix = clampf(_mix, 0.f, 1.f);

    float buf[2][FRAME_BUFFER_SIZE];
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
        {
            const float x = in[c][i];
            buf[c][i] = x + dsat * (sat(x * gin) - x);
        }

    // the sections one after the other, their coefficients ramped from the last frame's to this one's
    constexpr float kStep = 1.f / FRAME_BUFFER_SIZE;
    for (int s = 0; s < kSections; s++)
    {
        Coef c = _cur[s];
        const Coef &e = _target[s];
        const Coef d = {(e.a1 - c.a1) * kStep, (e.a2 - c.a2) * kStep, (e.a3 - c.a3) * kStep,
                        (e.c0 - c.c0) * kStep, (e.c1 - c.c1) * kStep, (e.c2 - c.c2) * kStep};
        State l = _st[0][s], r = _st[1][s];
        float *bl = buf[0], *br = buf[1];
        for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
        {
            c.a1 += d.a1, c.a2 += d.a2, c.a3 += d.a3, c.c0 += d.c0, c.c1 += d.c1, c.c2 += d.c2;
            {
                const float v0 = bl[i];
                const float v3 = v0 - l.ic2;
                const float v1 = c.a1 * l.ic1 + c.a2 * v3;
                const float v2 = l.ic2 + c.a2 * l.ic1 + c.a3 * v3;
                l.ic1 = 2.f * v1 - l.ic1;
                l.ic2 = 2.f * v2 - l.ic2;
                bl[i] = c.c0 * v0 + c.c1 * v1 + c.c2 * v2;
            }
            {
                const float v0 = br[i];
                const float v3 = v0 - r.ic2;
                const float v1 = c.a1 * r.ic1 + c.a2 * v3;
                const float v2 = r.ic2 + c.a2 * r.ic1 + c.a3 * v3;
                r.ic1 = 2.f * v1 - r.ic1;
                r.ic2 = 2.f * v2 - r.ic2;
                br[i] = c.c0 * v0 + c.c1 * v1 + c.c2 * v2;
            }
        }
        _cur[s] = e;
        _st[0][s] = l, _st[1][s] = r;
    }

    // the cascade's gain, the output limited softly, mixed with the dry input
    const float dg = (_gain_target - _gain) * kStep;
    float gain = _gain;
    for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
    {
        gain += dg;
        for (int c = 0; c < 2; c++)
        {
            const float x = in[c][i];
            out[c][i] = x + mix * (limit(buf[c][i] * gain) - x);
        }
    }
    _gain = _gain_target;
}

namespace
{
    // the response's row of column X (0 ... kCurveW - 1): +15 dB at the top (the cascade's peak is +12 dB at most),
    // -30 dB at the bottom
    constexpr float kTopDb = 15.f, kRangeDb = 45.f;

    int curve_y(const Shape *sh, float gain, int x)
    {
        float h2 = gain * gain;
        for (int s = 0; s < kSections; s++)
            h2 *= mag2(sh[s], _tanx[x] / sh[s].g);
        const int y = kCurveY0 + (int)((kTopDb - 10.f * log10f(h2 + 1e-12f)) * (kCurveH / kRangeDb));
        return y < kCurveY0 ? kCurveY0 : y > kCurveY0 + kCurveH - 1 ? kCurveY0 + kCurveH - 1 : y;
    }
} // namespace

void engine::draw()
{
    const int model = _model < 0 ? 0 : _model >= (int)LEN_OF(kModels) ? (int)LEN_OF(kModels) - 1 : _model;
    const Model &md = kModels[model];
    const int frames = md.frames;

    // the model's name, centered above the response (as SEQ/EuclidRythm's step)
    gfx::drawStringCenter(64, 12, md.name, 0);

    // scale as ticks around the response, not to be mistaken for the dotted frames: 100 Hz, 1 kHz, 10 kHz under it,
    // 0 dB left and right of it
    for (float f : {100.f, 1000.f, 10000.f})
    {
        const int x = kCurveX0 + (int)(log2f(f / 20.f) * ((kCurveW - 1) / 9.9658f) + .5f);
        gfx::drawLine(x, kCurveY0 + kCurveH, x, kCurveY0 + kCurveH + 1);
    }
    {
        const int y = kCurveY0 + (int)(kTopDb * (kCurveH / kRangeDb));
        gfx::drawLine(kCurveX0 - 2, y, kCurveX0 - 1, y);
        gfx::drawLine(kCurveX0 + kCurveW, y, kCurveX0 + kCurveW + 1, y);
    }

    // the two frames Morph is between, dotted (with Freq and Reso as they are now): where the morph comes from and
    // goes to
    const float morph = clampf(engine::getParamValueModulated_f32(&_morph), 0.f, 1.f);
    const float shift = engine::getParamValueModulated_f32(&_freq);
    const float reso = clampf(engine::getParamValueModulated_f32(&_reso), 0.f, 1.f);
    const float reso_mul = exp2f((reso * 2.f - 1.f) * 2.f);
    int i = (int)(morph * (frames - 1));
    if (i > frames - 2)
        i = frames - 2;
    for (int j = i; j <= i + 1; j++)
    {
        Shape sh[kSections];
        // just inside the frame's own segment, so that the last frame is not taken for the end of the one before
        const float at = (j == i ? j + 1e-3f : j - 1e-3f) / (frames - 1);
        const float gain = shapes(model, at, shift, reso_mul, sh);
        for (int x = (j - i); x < kCurveW; x += 2)
            gfx::setPixel(kCurveX0 + x, curve_y(sh, gain, x));
    }

    // the response now (the one process() filters with, modulation and all), solid
    {
        Shape sh[kSections];
        memcpy(sh, _shape, sizeof(sh));
        int last_y = curve_y(sh, _gain_target, 0);
        for (int x = 1; x < kCurveW; x++)
        {
            const int y = curve_y(sh, _gain_target, x);
            gfx::drawLine(kCurveX0 + x - 1, last_y, kCurveX0 + x, y);
            last_y = y;
        }
    }

    // where Morph is: a tick for each frame, a block at the position
    {
        constexpr int y = 55;
        gfx::drawLine(kCurveX0, y, kCurveX0 + kCurveW - 1, y);
        for (int j = 0; j < frames; j++)
        {
            const int x = kCurveX0 + j * (kCurveW - 1) / (frames - 1);
            gfx::drawLine(x, y - 2, x, y + 2);
        }
        gfx::fillRect(kCurveX0 + (int)(morph * (kCurveW - 1)) - 1, y - 3, 3, 7);
    }
}

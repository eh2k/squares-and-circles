// Copyright (C)2026 - E.Heidt
//
// Author: E.Heidt (eh2k@gmx.de)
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

// Drum loops in time with the clock (README.md): a 16th of the clock is a 16th of the loop. The loops are flash blobs
// that begin with "!LOOP" (break_pack.py makes them from WAVs): DRUMS/<name>.loop (app/DRUMS/Breaks/loops/*.loop, the
// data of this app, loops/README.md) or <name>.loop (an upload of the user's), found in the flash's folder SYSTEM/ at
// the start and offered by the parameter Loop. Pitch: a V_OCT knob (with the V/OCT input), 0 V the loop's own pitch.
// Beats (the default): each step starts its 16th at Pitch's speed, from its attack (the blob's lead: a hit may begin
// before its 16th) to the next one's, cut by the next step, or, when it ends before it (a slower clock, a higher
// Pitch), its end looped with crossfades: the loop at the clock's tempo and its own pitch. Slice: the same with gaps
// instead of the loops. Tape: the loop at the tempo of the clock as a record at another speed (its pitch goes with the
// tempo, Pitch not used), a phase lock keeps it on the steps. The accent input restarts the loop (sequencer reset).
// Var: the probability that a step plays another 16th of the loop than its own (one at the same place in the beat);
// Repeat: that the steps play those before again (Rep.Len). The triggers BD, SD, HH (a kit's own TRIGs and MIDI
// notes): a 16th of that kind, the loop's position set there (trigger(); without a clock a drum kit of the loop's
// hits).
//
// A blob (loop_header): the loop resampled to slice samples a 16th (the drummer's drift taken out: the hits on the
// 16ths), the 16ths its map stores (bars play parts of other bars again), as block ADPCM (a byte and 16 codes of
// `bits` bits a block of 16 samples, a predictor of `order`), and the level of its highs. Each voice decodes its own
// stream from the start of a 16th on (hist: the predictor's samples there) into a ring of the last 64 samples, which
// the interpolation reads; a voice plays its own loop (another loop chosen: the voice before fades out in its own).

#pragma GCC optimize("Os") // for size: mkmodule's -O3 comes after the build_flags of a magic comment

#include "../../squares-and-circles-api.h"
#include "break_kernel.h"
#include "stmlib/dsp/filter.h"

// the blob (break_pack.py write_blob()), little-endian; the tables at the offsets, from the blob's start
struct loop_header
{
    char magic[5];        // "!LOOP"
    uint8_t version;      // 1
    uint16_t header_size; // 80
    float rate;           // stored samples a second
    uint16_t slice;       // samples a 16th, a multiple of BLOCK
    uint8_t steps;        // 16ths of the loop as played, 1 ... MAX_STEPS
    uint8_t slices;       // 16ths stored
    uint8_t bits;         // 2 ... 4 (ADPCM), 16 (raw)
    uint8_t order;        // the predictor's, 2 or 4
    uint8_t block;        // samples a block, BLOCK
    uint8_t block_bytes;  // 1 + 2 bits (ADPCM), 32 (raw)
    uint8_t hf_step;      // a level of the highs for that many blocks, 0: no highs
    uint8_t reserved[3];
    float hf_cutoff, hf_lp; // the highs' highpass and lowpass, Hz at the loop's own speed
    float hf_norm, hf_e0;   // the noise's RMS 1; a level q: hf_e0 * 2^((q - 1) / 2) LSBs
    uint32_t map;   // [steps]: the stored 16th of each step
    uint32_t cont;  // [slices]: 1, the next stored 16th goes on in the recording (else the app does not play on)
    uint32_t coef;  // [8][order] int16: the predictors, Q12
    uint32_t hist;  // [slices][order] int16: the samples before each stored 16th, the last first
    uint32_t peaks; // [128]: the display, 128 columns over the loop as played, each its largest |sample| as 0 ... 127
    uint32_t hf;    // [levels / 2]: the highs' level of each hf_step blocks, 4 bits (the even one in the lower nibble)
    uint32_t data, data_len; // the blocks
    uint32_t info;  // what made it, a C string
    uint32_t size;  // of the blob
    // version 2 (88 bytes; version 1 ends before: its leads 0)
    uint32_t lead;      // [slices]: each stored 16th's lead, blocks: its attack begins that early (break_pack.py
                        // attack_leads()), where Beats and Slice start it and end the 16th before it
    uint32_t lead_hist; // [slices][order] int16: the samples before each lead's start, the last first
};
static_assert(sizeof(loop_header) == 88, "loop_header");
constexpr uint32_t HEADER_V1 = 80;

constexpr int BLOCK = 16;     // samples a block
constexpr int MAX_STEPS = 128; // the steps of a loop (break_pack.py MAX_STEPS)
constexpr int MAX_ORDER = 4;
constexpr int MAX_LOOPS = 64;  // the loops the parameter offers
constexpr int NAME = 9; // characters of a loop's name shown and kept (break_pack.py: at most 9; ">" and 9 end at
                        // x 68, the right column's text from x 72)
constexpr int FADE = 48; // fade in/out of a voice, samples (1 ms)
constexpr float FADE_STEP = 1.f / FADE;
constexpr float JUMP = 0.1f;   // Tape: an error over a tenth of a step jumps (crossfade), a smaller one is evened out
constexpr int TEMPO_STEPS = 8; // the tempo: the mean step of the last ones (the steps come at frames: +-1 frame)
constexpr int RING = 512; // decoded samples a voice keeps (a power of 2): the kernel's taps, 2 blocks ahead and Beats'
                          // loop with its crossfade behind (LOOP_S + XFADE_S + KHALF + 3 BLOCK)
constexpr int ENVS = RING / BLOCK; // the highs' levels of the blocks in the ring
constexpr float REBASE = 1024; // a voice's t and done go back by this (a multiple of RING): t's fraction stays exact
constexpr int KHALF = KERNEL_TAPS / 2;
// Beats: the end of a 16th looped when the next step is after it (any gap: played on, a gap under XFADE_S played the
// next stored 16th's first ms before its step, an attack early or, where the recording does not go on, another bar's:
// pops of the Amen at 130 ... 138 BPM, near its own 137.9, 2026-12-07): a jump back by what is to fill and
// the crossfade (LOOP_MIN_S ... LOOP_S, under half the 16th and what the ring holds), so that one jump fills a gap of
// up to LOOP_S - XFADE_S; the crossfade at equal power (the tail and the part before it are not alike: linear, they
// dipped by 3 dB in its middle); a second jump and each after LOOP_DECAY softer (a tail at a steady level buzzed at
// the loop's rate; the first one too made a dip of 3 dB before each step at 120 BPM, 2026-12-06)
constexpr float LOOP_S = 0.034f, LOOP_MIN_S = 0.012f, XFADE_S = 0.006f, LOOP_DECAY = 0.7f;
constexpr float PITCH_MAX = 2.f; // Pitch: +-2 octaves (the interpolation reads at most 4 times the stored rate)
static_assert(KHALF + 2 * BLOCK + BLOCK <= RING, "RING");

// a loop as the voices play it: the blob's header (a copy, the floats aligned) and its tables
struct loop_data
{
    loop_header h;
    const uint8_t *map, *cont, *coef, *hist, *peaks, *hf, *data;
    const uint8_t *lead, *lead_hist; // nullptr: version 1, no leads
    int32_t steps;      // 16ths of the loop as played
    int32_t played;     // the loop as played (the steps), stored samples
    int32_t stored;     // the stored 16ths, samples
    float src_per_step; // its samples a 16th
    float src_inc;      // its own speed in its samples per output sample
    uint32_t known[8];  // the stored 16ths is_hit() has looked at, a bit each (none when the loop comes)
    uint32_t hits[8];   // of those the ones with an attack (Repeat repeats only those)
};
// two: the loop chosen and the one before it, in which a voice may still fade out
static loop_data _ld[2];
static int _ld_cur = 0;

// the loops in the flash, by name: the blob, the label of the parameter (">" and the name), the steps
struct loop_entry
{
    const uint8_t *blob;
    char label[NAME + 2];
    uint8_t steps;
};
static loop_entry _loops[MAX_LOOPS];
static const char *_loop_labels[MAX_LOOPS];
static const char *_none_label[] = {">none"};
static int32_t _loop_count = 0;
static int32_t _loaded = -1; // the loop of _ld[_ld_cur], -1: none yet
static int32_t _want = 0;    // the loop chosen (modulated), switched to at the next step
// the patch keeps the loop by its name too: its number changes when loops come or go
static char _state[NAME + 2] = {};

enum
{
    MODE_BEATS,
    MODE_SLICE,
    MODE_TAPE,
};
static const char *mode_names[] = {"Beats", "Slice", "Tape"};
static const char *rep_len_names[] = {"Rnd", "1/4", "1/8", "1/16", "1/32"}; // Rep.Len: REP_RND - its value
enum
{
    REP_32, // the first half of the 16th before, twice in the step
    REP_16, // the 16th before
    REP_8,  // the 2 16ths before
    REP_4,  // the 4 16ths before
    REP_RND // each time one of them that may begin there
};

static float _pitch = 0.f; // V_OCT, summed into engine::cv(): 0 V the loop's own pitch
static int32_t _loop = 0;
static int32_t _mode = MODE_BEATS;
static int32_t _var = 0;    // Var, %: the probability that a step plays another 16th than its own
static int32_t _repeat = 0; // Repeat, %: the probability that a step plays the 16th of the step before again
static int32_t _comb = 0;   // Comb, %: the comb's feedback (comb())
static int32_t _rep_pitch = 0; // Rep.Pit: semitones a repeat plays higher (lower) than the one before (on_step())

// Comb: FX/Delay on the mono loop at t=1 (1/32 of a beat), Pan 0 (all the input into the right line of its ping-pong),
// Feedb g, D/W 1, Color 0.5, in stereo as Delay: the right line gets g (its left read + 2 x), the left g (its right
// read), each read T before; L = x + the left read, R = x + the right read. The echoes go right (T), left (2 T),
// right (3 T) ... each g softer; their mean is the comb y(n) = x(n) + g y(n - T) (T a 32nd of a beat, 15.6 ms at
// 120 BPM: a tone at 1 / T, 64 Hz there, with its harmonics). Delay's two lines of 1 s are two of COMB_LEN samples here
// (T up to 42.7 ms: 44 BPM; under it T stays there), int16 and clipped as Delay's (at 100 % it rings on); the input
// into the right line through Delay's filters at Color 0.5 (one-pole lowpass at 20 kHz, highpass at 20 Hz, stmlib's
// with FREQUENCY_DIRTY as Delay's: without them its right output was 20 dB off a model of it, with them 81 dB)
constexpr int COMB_LEN = 2048; // a power of 2
static int16_t *_comb_line = nullptr; // malloc() in setup(): [0, COMB_LEN) the left line, then the right; nullptr: none
static float *_out_r = nullptr;       // the right output (OUT_AUDIO_R: this engine stereo), nullptr: mono
static stmlib::OnePole _comb_lp, _comb_hp; // Delay's Color at 0.5 on the input
static int32_t _comb_w = 0;           // where the next sample goes
static float _comb_t = 0.f;           // T in samples, smoothed as Delay's
static int32_t _rep_len = 0; // Rep.Len: what Repeat repeats, REP_RND - it (the choice from Rnd down to 1/32)

// the triggers: each an instrument of the kit (setupMultiTrigs(): a TRIG of its own on the I/O page and its MIDI key)
// that plays a 16th of its kind and sets the loop's position there (trigger())
enum
{
    INST_BD,
    INST_SD,
    INST_HH,
    INSTS
};
static const char *inst_names[] = {"BD", "SD", "HH"};
static std::pair<uint8_t, uint8_t> inst_keys[] = {{36, INST_BD}, {38, INST_SD}, {42, INST_HH}, {0xFF, 0}};
static uint32_t _var_rnd = 33333; // Var's and Repeat's xorshift32

// a voice plays a loop from the start of a 16th on; a new one (a jump, a slice, another loop) fades in while the one
// before fades out
struct voice
{
    const loop_data *L = nullptr;
    int32_t base = 0; // where t = 0 is in the loop as played (0 ... played - 1): base + t the phase lock's and the
                      // display's position. Not a float of its own summed: the steps of a float of up to played
                      // (1/128 sample at 2^16) made each increment up to 1 % off, the position ran from the sound
    float t = 0;      // its stored samples since its start (less REBASE now and then): the interpolation's
    float inc = 0;    // stored samples per output sample
    float left = 0;   // its samples to play before it fades out by itself (Slice: the slice's end; Tape: 2 steps)
    float gain = 0;
    float fade = 0;   // per sample: +FADE_STEP in, -FADE_STEP out, 0 steady
    // Beats: the 16th's end looped. loop_end the 16th's end in t, 0: no loop; at loop_end - xf_len a jump back by
    // loop_len begins, t2 the head it goes to, crossfaded (xf 0 ... 1 by xf_step a sample, 0: none); lg the level of
    // what plays (LOOP_DECAY less with each jump but the first), jumps how many were made
    float loop_end = 0, loop_len = 0, xf_len = 0;
    float t2 = 0, xf = 0, xf_step = 0, lg = 0; // lg: 1 from voice_init() on (all 0: the voices in .bss, not the .bin)
    int32_t jumps = 0;
    int32_t next = 0; // the stored sample it decodes next, a block's first
    int32_t done = 0; // its samples decoded since its start (less REBASE ...): ring[k % RING] is sample k
    int32_t h[MAX_ORDER] = {}; // the predictor's samples before, the last first
    int16_t ring[RING] = {};
    float env[ENVS] = {}; // the highs' level of the decoded blocks (block k at env[k % ENVS]), normalized
};

// the noise of the highs through its highpass and lowpass (4th order each: 4 biquads), their corners times the speed
// of the voice playing (set when it or the loop changed)
struct biquad
{
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process(float x)
    {
        const float y = b0 * x + z1; // transposed direct form II (break_pack.py butter4())
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};
static biquad _hf_filter[4];
static float _hf_speed = 0;                 // the speed the filters are set for, 0: none yet
static const loop_data *_hf_loop = nullptr; // and the loop
static float _hf_gain = 0;                  // 1 / sqrt(speed): the noise's RMS 1 in a band of another width
static uint32_t _hf_rnd = 22222;
static voice _v[2];
static voice _scratch;                  // measure(): the head of a 16th decoded
static uint32_t _trig_rnd = 44444;      // trigger()'s xorshift32 (Var's and Repeat's draws stay as they were)
// the stored 16ths of the loop playing by kind (classify()): 0 none, 1 + INST_*; what measure() found of each (its
// share of the lows, 0 ... 65535; its level, 1/16 dB) until all are measured
static uint8_t _cls[MAX_STEPS];
static uint16_t _cls_low[MAX_STEPS];
static int16_t _cls_band[MAX_STEPS];
static int32_t _cls_next = 0; // the next one to measure (measure())
static bool _cls_ready = false; // all measured, _cls set (classify())
// the one measure() decodes: its stored 16th (-1: none yet), its samples to take, those taken, two lowpasses' states,
// the energies under 150 Hz and in all, the lowpasses' coefficient
static int32_t _ms_k = -1, _ms_n = 0, _ms_i = 0;
static float _ms_y1 = 0, _ms_y2 = 0, _ms_el = 0, _ms_eb = 0, _ms_a = 0;
static int32_t _offset = 0;   // trigger(): the loop's position at the steps since the reset, plus this
static int32_t _skip = 0;     // trigger(): the steps its 16th plays on (no step starts the voice again)
static int _cur = 0; // the voice of the step, the other one fades out

// the clock: when the last step came and the mean of the steps before, in frames
static uint32_t _t_step = 0;
static uint32_t _step_ts[TEMPO_STEPS];
static uint32_t _step_n = 0; // steps in _step_ts since the tempo restarted
static float _fps = 0;       // frames a step, 0: none yet
static int32_t _step = -1;   // the loop's 16th of the step, -1: none yet
static int32_t _played[4];   // Repeat: the 16ths of the last steps, [0] the last one
static int32_t _played_n = 0; // how many of them since a reset or another loop came (at most 4)
static int32_t _rep[4];      // the group a repeat plays, the first ...
static int32_t _rep_at = 0, _rep_left = 0; // ... the next one of it to play, the steps left of it
static bool _half = false;   // Rep.Len 1/32: the step's 16th again at the middle of the step (process())
static int32_t _rep_n = 0;   // the repeats in a row so far (Rep.Pit: this many times its semitones), 0: none
static bool _running = false;
static bool _reset_last = false; // the step before was a reset

// an int16 of the blob (its tables need no alignment)
static inline int32_t rd16(const uint8_t *p)
{
    return (int16_t)(p[0] | (p[1] << 8));
}

// the blob into L: its header checked, the tables found; false: not one this app can play
static bool load(loop_data &L, const uint8_t *blob, size_t size)
{
    if (blob == nullptr || size < HEADER_V1)
        return false;
    memset(&L.h, 0, sizeof(L.h));
    const uint32_t header_size = blob[6] | (blob[7] << 8); // version 1: 80 bytes, the leads' offsets 0
    memcpy(&L.h, blob, header_size >= sizeof(L.h) && size >= sizeof(L.h) ? sizeof(L.h) : HEADER_V1);
    const loop_header &h = L.h;
    for (int i = 0; i < 5; i++) // not memcmp(): a firmware before it was whitelisted would not load the app
        if (h.magic[i] != "!LOOP"[i])
            return false;
    const bool v2 = h.version == 2 && h.header_size >= sizeof(loop_header);
    if (!(v2 || (h.version == 1 && h.header_size >= HEADER_V1)) || h.block != BLOCK || h.size > size)
        return false;
    if (v2 && (h.lead + h.slices > h.size || h.lead_hist + 2u * h.slices * h.order > h.size))
        return false;
    if (h.slice == 0 || h.slice % BLOCK || h.steps == 0 || h.steps > MAX_STEPS || h.slices == 0 ||
        (h.order != 2 && h.order != 4) || h.rate <= 0.f)
        return false;
    if (!(h.bits >= 2 && h.bits <= 4 && h.block_bytes == 1 + 2 * h.bits) && !(h.bits == 16 && h.block_bytes == 32))
        return false;
    if (h.data_len != (uint32_t)h.slices * h.slice / BLOCK * h.block_bytes || h.data + h.data_len > h.size)
        return false;
    L.map = blob + h.map, L.cont = blob + h.cont, L.coef = blob + h.coef, L.hist = blob + h.hist;
    L.peaks = blob + h.peaks, L.hf = blob + h.hf, L.data = blob + h.data;
    L.lead = v2 ? blob + h.lead : nullptr, L.lead_hist = v2 ? blob + h.lead_hist : nullptr;
    for (int s = 0; s < h.steps; s++)
        if (L.map[s] >= h.slices)
            return false;
    for (int k = 0; L.lead && k < h.slices; k++)
        if (L.lead[k] * BLOCK >= h.slice)
            return false;
    L.steps = h.steps;
    L.played = h.steps * h.slice;
    L.stored = h.slices * h.slice;
    L.src_per_step = (float)h.slice;
    L.src_inc = h.rate / (float)SAMPLE_RATE;
    return true;
}

// the loops of a folder of the flash (SYSTEM/DRUMS: the blobs DRUMS/<name>.loop) into _loops, by name: each blob
// <name>.loop that is a loop of this app, a name once (the first one)
static void scan(const char *folder)
{
    DIR dir;
    FILINFO fno;
    char path[24];
    snprintf(path, sizeof(path), "SYSTEM/%s", folder);
    if (f_opendir(&dir, path) != FR_OK)
        return;
    while (_loop_count < MAX_LOOPS && f_findnext(&dir, &fno) == FR_OK)
    {
        const size_t n = strlen(fno.fname);
        if ((fno.fattrib & AM_DIR) || n <= 5 || strcmp(fno.fname + n - 5, ".loop"))
            continue;
        char blob_name[48];
        snprintf(blob_name, sizeof(blob_name), "%s%s%s", folder, *folder ? "/" : "", fno.fname);
        size_t size = 0;
        const uint8_t *blob = machine::fs_read(blob_name, &size);
        if (!load(_ld[0], blob, size))
            continue;
        loop_entry e = {blob, {}, (uint8_t)_ld[0].steps};
        snprintf(e.label, sizeof(e.label), ">%.*s", (int)(n - 5 < NAME ? n - 5 : NAME), fno.fname);
        int i = _loop_count;
        for (; i > 0 && strcmp(_loops[i - 1].label, e.label) > 0; i--)
            ;
        if (i > 0 && !strcmp(_loops[i - 1].label, e.label))
            continue;
        memmove(&_loops[i + 1], &_loops[i], (_loop_count - i) * sizeof(loop_entry));
        _loops[i] = e;
        _loop_count++;
    }
    f_closedir(&dir);
}

static int32_t find_loop(const char *name)
{
    for (int32_t i = 0; i < _loop_count; i++)
        if (!strcmp(_loops[i].label + 1, name))
            return i;
    return -1;
}

static inline bool voice_on(const voice &v)
{
    return v.gain > 0.f || v.fade > 0.f;
}

// the loop chosen into the other slot: the voices start in it from now on, a voice in the one before fades out
// whether the stored 16th k has an attack (Repeat repeats only those: one without, a tail or silence, repeated is a
// gap): the ADPCM scale of its first blocks (from its lead on, a quarter of the 16th after its start) 2 steps (6 dB)
// over the highest of the 4 blocks before, or the level of its highs there 2 steps (6 dB) over theirs (the player makes
// its highs of those levels: a hi-hat that the band does not show). The scale follows the predictor's error, the
// transients: of the 932 16ths of app/DRUMS/Breaks/loops with stored samples before them, 584 with an attack in the
// decoded band (its first difference's energy 8 dB over the 4 blocks before), it took all but 1, and 4 of the 281
// without one (under 5 dB) by the scale alone (2026-12-06). With no samples stored before it (cont of the 16th before
// 0) and in a raw blob (no scale) a 16th counts as one. A 16th when Repeat asks for it, kept (L.known): all of a loop
// when it came took a frame of 42 ... 51 % on the O_C T4.0 (13 % without), the blocks' bytes read from the flash
// (the Amen: 950 of them); one is lead + a quarter + 4 of them (the Amen: about 25)
static bool is_hit(loop_data &L, int32_t k)
{
    const uint32_t bit = 1u << (k & 31);
    if (L.known[k >> 5] & bit)
        return L.hits[k >> 5] & bit;
    const loop_header &h = L.h;
    const int32_t bps = h.slice / BLOCK, nb = h.slices * bps, head = bps / 4 > 2 ? bps / 4 : 2;
    bool hit = h.bits == 16 || !L.cont[(k + h.slices - 1) % h.slices];
    if (!hit)
    {
        const int32_t lead = L.lead ? L.lead[k] : 0, b0 = k * bps - lead; // the attack's first block
        int32_t hs = 0, bs = 0, hh = 0, bh = 0;
        for (int32_t j = b0 - 4; j < b0 + lead + head; j++)
        {
            const int32_t b = j < 0 ? j + nb : j >= nb ? j - nb : j; // before the first 16th: the last's blocks
            const int32_t sc = L.data[b * h.block_bytes] & 31;
            const int32_t q = h.hf_step ? b / h.hf_step : 0;
            const int32_t hf = h.hf_step ? (L.hf[q >> 1] >> ((q & 1) * 4)) & 15 : 0;
            int32_t &s_max = j < b0 ? bs : hs, &h_max = j < b0 ? bh : hh;
            s_max = sc > s_max ? sc : s_max;
            h_max = hf > h_max ? hf : h_max;
        }
        hit = hs - bs >= 2 || hh - bh >= 2;
    }
    L.known[k >> 5] |= bit;
    if (hit)
        L.hits[k >> 5] |= bit;
    return hit;
}

static void switch_loop(int32_t i)
{
    if (!load(_ld[_ld_cur ^ 1], _loops[i].blob, 1u << 30)) // checked by scan()
        return;
    memset(_ld[_ld_cur ^ 1].known, 0, sizeof(_ld[0].known)); // its 16ths looked at when Repeat asks (is_hit())
    memset(_ld[_ld_cur ^ 1].hits, 0, sizeof(_ld[0].hits));
    _ld_cur ^= 1;
    _loaded = i;
    _step = -1; // the next step starts a voice (Tape: not on from the step before, another loop's)
    _played_n = _rep_left = 0; // Repeat: none of the loop before
    _half = false;             // nor a 32nd of it to come (its _step is gone)
    _rep_n = 0;
    _cls_next = 0;             // its 16ths' kinds measured anew (measure(), classify())
    _cls_ready = false;
    _ms_k = -1;
    _offset = _skip = 0;       // a trigger's position was the loop before's
}

// a stored 16th's lead in samples (0 for a blob of version 1)
static inline int32_t lead_of(const loop_data &L, int32_t k)
{
    return L.lead ? L.lead[k] * BLOCK : 0;
}

// the voice v set to play from the step's 16th on, from lead samples before it (Beats and Slice: its attack), fading
// in; end: Beats, the 16th's end in its t (the next attack's start); fill: the stored samples to play after it until
// the next step (its end looped when that is more than the crossfade)
static void voice_init(voice &v, int32_t step, float inc, float left, int32_t lead, float end, float fill)
{
    const loop_data &L = _ld[_ld_cur];
    v.L = &L;
    v.base = (step * L.h.slice - lead + L.played) % L.played;
    v.t = 0.f;
    v.inc = inc;
    v.left = left;
    v.gain = 0.f;
    v.fade = FADE_STEP;
    v.next = (L.map[step] * L.h.slice - lead + L.stored) % L.stored;
    if (lead) // the predictor's samples before the lead's start (at a 16th's start decode_block() takes its hist)
    {
        const uint8_t *p = L.lead_hist + L.map[step] * L.h.order * 2;
        for (int i = 0; i < L.h.order; i++)
            v.h[i] = rd16(p + 2 * i);
    }
    v.done = 0;
    memset(v.ring, 0, sizeof(v.ring)); // the samples before its start: 0 (under the fade-in)
    v.xf = 0.f, v.lg = 1.f, v.jumps = 0;
    v.loop_end = 0.f;
    v.xf_len = XFADE_S * L.h.rate;
    if (fill > 0.f) // a gap: its end looped (the jump's crossfade before the end, the next step after it)
    {
        const float slice = end;
        float len = fill + v.xf_len + 0.001f * L.h.rate;
        const float lo = LOOP_MIN_S * L.h.rate, hi = LOOP_S * L.h.rate;
        len = len < lo ? lo : len > hi ? hi : len;
        const float room = (float)(RING - KHALF - 4 * BLOCK) - v.xf_len; // what the ring holds behind
        len = len < room ? len : room;
        len = len < 0.5f * slice ? len : 0.5f * slice;
        v.loop_len = len;
        v.loop_end = end;
        v.xf_step = inc / v.xf_len;
    }
}

// the next of the loop's two voices plays so (voice_init()), the one before fades out
static void voice_start(int32_t step, float inc, float left, int32_t lead = 0, float end = 0.f, float fill = 0.f)
{
    voice &old = _v[_cur];
    if (voice_on(old))
        old.fade = -FADE_STEP;
    _cur ^= 1;
    voice_init(_v[_cur], step, inc, left, lead, end, fill);
}

// the codes of a block of ADPCM into the ring: the predictor's order and the bits a code known to the compiler
// (decode_block() calls the one of the blob's): a decoder for any of them took 10 % more of the app's instructions in
// its busiest frame (2026-12-06, test_qemu, the Amen: 21370 against 19329; 1 KB of code less)
template <int ORDER, int BITS>
static void decode_adpcm(voice &v, const uint8_t *b)
{
    // the predictor (the sum of |c| * 32768 under 2^31: break_pack.py COEF_SUM_MAX), the scale: 3 dB steps
    // (break_pack.py SCALES)
    static const uint16_t scales[32] = {1,   1,   2,    3,    4,    6,    8,    11,   16,    23,    32,
                                        45,  64,  91,   128,  181,  256,  362,  512,  724,   1024,  1448,
                                        2048, 2896, 4096, 5793, 8192, 11585, 16384, 23170, 32768, 46341};
    int32_t coef[ORDER], h[ORDER];
    for (int i = 0; i < ORDER; i++)
        coef[i] = rd16(v.L->coef + ((b[0] >> 5) * ORDER + i) * 2), h[i] = v.h[i];
    const int32_t scale = scales[b[0] & 31];
    const uint8_t *p = b + 1;
    uint32_t acc = 0; // the codes, LSB first
    int32_t n = 0;
    for (int j = 0; j < BLOCK; j++)
    {
        if (n < BITS)
        {
            acc |= (uint32_t)*p++ << n;
            n += 8;
        }
        int32_t c = (int32_t)(acc & ((1u << BITS) - 1));
        acc >>= BITS;
        n -= BITS;
        if (c >= 1 << (BITS - 1))
            c -= 1 << BITS;
        int32_t pred = 0;
        for (int i = 0; i < ORDER; i++)
            pred += coef[i] * h[i];
        int32_t s = (pred >> 12) + (((2 * c + 1) * scale) >> 1);
        s = s < -32768 ? -32768 : s > 32767 ? 32767 : s;
        v.ring[(v.done + j) & (RING - 1)] = (int16_t)s;
        for (int i = ORDER - 1; i > 0; i--)
            h[i] = h[i - 1];
        h[0] = s;
    }
    for (int i = 0; i < ORDER; i++)
        v.h[i] = h[i];
}

// the block at v.next into the ring (break_pack.py decode_block(), bit for bit)
static void decode_block(voice &v)
{
    const loop_data &L = *v.L;
    const int32_t order = L.h.order;
    if (v.next % L.h.slice == 0) // the start of a stored 16th: the predictor's samples there
    {
        const uint8_t *p = L.hist + (v.next / L.h.slice) * order * 2;
        for (int i = 0; i < order; i++)
            v.h[i] = rd16(p + 2 * i);
    }
    const uint8_t *b = &L.data[(v.next / BLOCK) * L.h.block_bytes];
    switch (L.h.bits * 8 + order) // what break_pack.py makes: 2, 3, 4 bits, order 2 or 4; 16 bits raw
    {
    case 2 * 8 + 2: decode_adpcm<2, 2>(v, b); break;
    case 3 * 8 + 2: decode_adpcm<2, 3>(v, b); break;
    case 4 * 8 + 2: decode_adpcm<2, 4>(v, b); break;
    case 2 * 8 + 4: decode_adpcm<4, 2>(v, b); break;
    case 3 * 8 + 4: decode_adpcm<4, 3>(v, b); break;
    case 4 * 8 + 4: decode_adpcm<4, 4>(v, b); break;
    default: // raw (break_pack.py --bits 16): int16 little-endian, a reference
        for (int j = 0; j < BLOCK; j++)
            v.ring[(v.done + j) & (RING - 1)] = (int16_t)rd16(b + 2 * j);
    }
    if (L.h.hf_step)
    {
        const int32_t k = v.next / BLOCK / L.h.hf_step; // the stored block's level (one for hf_step of them)
        const int32_t q = (L.hf[k >> 1] >> ((k & 1) * 4)) & 15;
        v.env[(v.done / BLOCK) & (ENVS - 1)] =
            q ? L.h.hf_e0 * exp2f((float)(q - 1) * 0.5f) * (L.h.hf_norm / 32768.f) : 0.f;
    }
    v.done += BLOCK;
    v.next += BLOCK;
    if (v.next >= L.stored)
        v.next = 0;
}

// the voice's sound at t (its t, or Beats' jump back): the windowed sinc between its samples (break_pack.py
// interp()), and *hf the level of the highs there (between the blocks' centers)
static inline float read(voice &v, float t, float *hf)
{
    const int32_t i = (int32_t)t;
    const int32_t blk = i / BLOCK;
    while (v.done < (blk + 2) * BLOCK) // the kernel's last tap i + KHALF, the next block's level
        decode_block(v);
    // the nearest phase's taps, int16 Q14 (their |sum| * 32768 under 2^31); the upper half of the phases: the row
    // of the phase mirrored, reversed (the kernel is even)
    const int32_t p = (int32_t)((t - (float)i) * KERNEL_PHASES + 0.5f);
    int32_t acc = 0;
    if (p <= KERNEL_PHASES / 2)
    {
        const int16_t *h = loop_kernel[p];
        for (int k = 0; k < KERNEL_TAPS; k++)
            acc += v.ring[(i - KHALF + 1 + k) & (RING - 1)] * h[k];
    }
    else
    {
        const int16_t *h = loop_kernel[KERNEL_PHASES - p];
        for (int k = 0; k < KERNEL_TAPS; k++)
            acc += v.ring[(i - KHALF + 1 + k) & (RING - 1)] * h[KERNEL_TAPS - 1 - k];
    }
    if (v.L->h.hf_step)
    {
        const float u = t * (1.f / BLOCK) - 0.5f;
        if (u < 0.f)
            *hf = v.env[0];
        else
        {
            const int32_t j = (int32_t)u;
            const float e0 = v.env[j & (ENVS - 1)], e1 = v.env[(j + 1) & (ENVS - 1)];
            *hf = e0 + (e1 - e0) * (u - (float)j);
        }
    }
    return (float)acc * (1.f / (16384.f * 32768.f));
}

static void render(voice &v, float *out, float *hf)
{
    if (!voice_on(v))
        return;
    for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
    {
        float e = 0.f;
        float s = read(v, v.t, &e);
        if (v.loop_end > 0.f && v.xf == 0.f && v.t >= v.loop_end - v.xf_len) // Beats: the jump back begins
        {
            v.t2 = v.t - v.loop_len;
            v.xf = 1e-6f;
        }
        float g = v.gain * v.lg;
        if (v.xf > 0.f) // the crossfade to t2 at equal power, the second time and after LOOP_DECAY softer
        {
            float e2 = 0.f;
            const float s2 = read(v, v.t2, &e2);
            const float w = v.xf * (0.5f * (float)M_PI);
            const float d = v.jumps ? LOOP_DECAY : 1.f;
            const float b = cosf(w), c = sinf(w) * d;
            s = s * b + s2 * c;
            e = e * b + e2 * c;
            v.t2 += v.inc;
            v.xf += v.xf_step;
            if (v.xf >= 1.f)
            {
                v.t = v.t2 - v.inc;
                v.xf = 0.f;
                v.lg *= d;
                v.jumps++;
            }
        }
        out[i] += s * g;
        hf[i] += e * g;
        v.t += v.inc;
        if (v.left > 0.f)
        {
            v.left -= v.inc;
            if (v.left <= 0.f && v.fade >= 0.f)
                v.fade = -FADE_STEP;
        }
        v.gain += v.fade;
        if (v.gain >= 1.f)
        {
            v.gain = 1.f;
            if (v.fade > 0.f)
                v.fade = 0.f;
        }
        else if (v.gain <= 0.f)
        {
            v.gain = v.fade = 0.f;
            break;
        }
    }
    // t, done and the ring's indices together, base the other way. Not a voice of Beats: its t stays in its 16th (at
    // most 65535), and gone back by REBASE its loop's jump went below 0, where (int32_t)t is not the sample before t
    // (2026-12-06: the kernel's phase negative, full-scale clicks)
    if (v.t >= REBASE && v.loop_end == 0.f)
    {
        v.t -= REBASE;
        v.done -= (int32_t)REBASE;
        v.base = (v.base + (int32_t)REBASE) % v.L->played;
    }
}

// RBJ's biquad (break_pack.py biquad_coefs())
static void biquad_set(biquad &f, bool lowpass, float hz, float q)
{
    const float w = 2.f * (float)M_PI * hz / (float)SAMPLE_RATE;
    const float c = cosf(w), a = sinf(w) / (2.f * q), a0 = 1.f + a;
    const float b1 = lowpass ? 1.f - c : -(1.f + c);
    f.b0 = f.b2 = 0.5f * (lowpass ? 1.f - c : 1.f + c) / a0;
    f.b1 = b1 / a0;
    f.a1 = -2.f * c / a0;
    f.a2 = (1.f - a) / a0;
}

// the highs of the frame, hf[] their level (both voices, with their gains): white noise through the filters of the
// loop L at the speed of the voice playing
static void render_hf(float *out, const float *hf, const loop_data &L, float speed)
{
    if (fabsf(speed - _hf_speed) > 0.002f * speed || _hf_loop != &L)
    {
        constexpr float Q[2] = {0.5411961f, 1.3065630f}; // Butterworth of 4th order
        float lp = L.h.hf_lp * speed, hp = L.h.hf_cutoff * speed; // under 0.45 of 48 kHz (Pitch +12 at 22 kHz)
        lp = lp < 0.45f * SAMPLE_RATE ? lp : 0.45f * SAMPLE_RATE;
        hp = hp < 0.9f * lp ? hp : 0.9f * lp;
        for (int k = 0; k < 2; k++)
        {
            biquad_set(_hf_filter[k], false, hp, Q[k]);
            biquad_set(_hf_filter[2 + k], true, lp, Q[k]);
        }
        _hf_speed = speed;
        _hf_loop = &L;
        _hf_gain = 1.f / sqrtf(speed);
    }
    for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
    {
        _hf_rnd ^= _hf_rnd << 13; // xorshift32 (break_pack.py noise())
        _hf_rnd ^= _hf_rnd >> 17;
        _hf_rnd ^= _hf_rnd << 5;
        float n = (float)(int32_t)_hf_rnd * (1.f / 2147483648.f);
        for (auto &f : _hf_filter)
            n = f.process(n);
        out[i] += n * hf[i] * _hf_gain;
    }
}

// the kinds of the stored 16ths with an attack (is_hit()), for the triggers: measure() decodes the first 40 ms from
// the attack (its lead) on, at most what the ring holds, and takes its level and the share of it under 150 Hz (two
// one-pole lowpasses); classify() then sets, by the loudest attack of the loop (top): BD within 9 dB of it with 15 % of
// lows or half of the most any of those has (and 2 % at least: Rapper's Delight's kicks have 2 ... 4 %, its snares
// under 1 %); SD within 12 dB; HH quieter with under 30 % (the hats of most loops are in the band under 5 kHz, quiet;
// the rest the tail of a kick). Of the 32 loops in loops/ (2026-12-06, played 16ths): 208 BD, 214 SD, 225 HH, 313
// none; all have BD, Hotline no SD, Rill no HH. A few blocks a frame, not all at once when a loop comes (as is_hit()
// did: 42 ... 51 % of a frame on the O_C T4.0)
static void classify();

// the 16ths' kinds measured on, up to blocks blocks decoded (process(): 8 a frame; a 16th takes 27 at 11025 Hz, the
// Amen's 25 with an attack in about 85 frames, 42 ms; triggers wait for it), then classify()
static void measure(int32_t blocks)
{
    loop_data &L = _ld[_ld_cur];
    const int32_t slices = L.h.slices < MAX_STEPS ? L.h.slices : MAX_STEPS; // more: none of a kind
    voice &v = _scratch;
    while (blocks > 0 && _cls_next < slices)
    {
        const int32_t k = _cls_next;
        if (_ms_k != k) // its first block
        {
            if (!is_hit(L, k))
            {
                _cls_band[k] = INT16_MIN;
                _cls_next++;
                blocks--;
                continue;
            }
            const int32_t lead = lead_of(L, k);
            v.L = &L;
            v.next = (k * L.h.slice - lead + L.stored) % L.stored;
            if (lead)
            {
                const uint8_t *p = L.lead_hist + k * L.h.order * 2;
                for (int i = 0; i < L.h.order; i++)
                    v.h[i] = rd16(p + 2 * i);
            }
            v.done = 0;
            _ms_n = (int32_t)(0.04f * L.h.rate) / BLOCK * BLOCK;
            _ms_n = _ms_n < RING - 2 * BLOCK ? _ms_n : RING - 2 * BLOCK;
            _ms_i = 0;
            _ms_y1 = _ms_y2 = _ms_el = 0.f;
            _ms_eb = 1e-9f;
            _ms_a = 1.f - expf(-2.f * (float)M_PI * 150.f / L.h.rate);
            _ms_k = k;
        }
        decode_block(v);
        blocks--;
        for (; _ms_i < v.done && _ms_i < _ms_n; _ms_i++)
        {
            const float x = (float)v.ring[_ms_i] * (1.f / 32768.f);
            _ms_y1 += _ms_a * (x - _ms_y1);
            _ms_y2 += _ms_a * (_ms_y1 - _ms_y2);
            _ms_el += _ms_y2 * _ms_y2;
            _ms_eb += x * x;
        }
        if (_ms_i >= _ms_n)
        {
            _cls_low[k] = (uint16_t)(_ms_el / _ms_eb * 65535.f);
            _cls_band[k] = (int16_t)(160.f * log10f(_ms_eb / (float)_ms_n)); // 10 log10, 1/16 dB
            _ms_k = -1;
            _cls_next++;
        }
    }
    if (_cls_next >= slices && !_cls_ready)
        classify();
}

static void classify()
{
    _cls_ready = true;
    const loop_data &L = _ld[_ld_cur];
    const int32_t n = L.h.slices < MAX_STEPS ? L.h.slices : MAX_STEPS;
    int32_t top = INT16_MIN, lowmax = 0;
    for (int32_t k = 0; k < n; k++)
        top = _cls_band[k] > top ? _cls_band[k] : top;
    for (int32_t k = 0; k < n; k++)
        if (_cls_band[k] != INT16_MIN && _cls_band[k] >= top - 9 * 16 && _cls_low[k] > lowmax)
            lowmax = _cls_low[k];
    for (int32_t k = 0; k < n; k++)
    {
        const int32_t rel = _cls_band[k] - top, low = _cls_low[k];
        uint8_t c = 0;
        if (_cls_band[k] != INT16_MIN)
        {
            if (rel >= -9 * 16 && (low >= 65535 * 15 / 100 || 2 * low >= lowmax) && low >= 65535 * 2 / 100)
                c = 1 + INST_BD;
            else if (rel >= -12 * 16)
                c = 1 + INST_SD;
            else if (low < 65535 * 30 / 100)
                c = 1 + INST_HH;
        }
        _cls[k] = c;
    }
}

static uint32_t trig_rnd()
{
    _trig_rnd ^= _trig_rnd << 13;
    _trig_rnd ^= _trig_rnd >> 17;
    _trig_rnd ^= _trig_rnd << 5;
    return _trig_rnd;
}

// the loop's voice plays its step t at once (trigger(): the voice before fades out in 1 ms, a loop's or a trigger's):
// from its attack to the next one in the recording (the 16th, and the one after it where the recording goes on into
// one without an attack), at the speed the loop's 16ths play at (Tape: the tempo's), then a fade-out of 1 ms. The
// 16ths it plays, 1 or 2
static int32_t trig_start(int32_t t)
{
    loop_data &L = _ld[_ld_cur];
    const int32_t k = L.map[t], slices = L.h.slices;
    const int32_t m = L.cont[k] && !is_hit(L, (k + 1) % slices) ? 2 : 1;
    const int32_t last = (k + m - 1) % slices;
    const int32_t lead = lead_of(L, k), next_lead = L.cont[last] ? lead_of(L, (last + 1) % slices) : 0;
    float inc;
    if (_mode == MODE_TAPE)
        inc = _fps > 0.f ? L.src_per_step / (_fps * FRAME_BUFFER_SIZE) : L.src_inc;
    else
    {
        float cv = engine::cv();
        CONSTRAIN(cv, -PITCH_MAX, PITCH_MAX);
        inc = L.src_inc * exp2f(cv);
    }
    const float len = (float)m * L.src_per_step + (float)(lead - next_lead);
    voice_start(t, inc, len - (float)FADE * inc, lead);
    return m;
}

// the triggers of the frame (a bit an instrument): one of them plays, the first of BD, SD, HH whose kind the loop has
// (none: nothing; before classify() has all: neither), a step of the loop whose 16th is of its kind: BD the first of
// them (the loop's first kick: mostly its start, the break from its top), SD and HH one of them at random where there
// are more. It sets the loop's position there: the step it belongs to (the one playing; in its second half the next
// one: a trigger a little before the clock's step) is that step, its 16th plays on the loop's voice at once
// (trig_start()), the steps it plays no step starts the voice again (_skip), and after them the loop goes on from
// there (Repeat and Var too). Not polyphonic: a trigger cuts the loop and a trigger before it, as a step does
static void trigger(uint32_t bits, uint32_t steps, uint32_t now)
{
    loop_data &L = _ld[_ld_cur];
    if (!_cls_ready)
        return;
    auto kind = [&](int32_t s) { return L.map[s] < MAX_STEPS ? _cls[L.map[s]] : 0; };
    for (int32_t inst = 0; inst < INSTS; inst++)
    {
        if (!(bits & (1u << inst)))
            continue;
        int32_t n = 0;
        for (int32_t s = 0; s < L.steps; s++)
            n += kind(s) == 1 + inst;
        if (n == 0)
            continue;
        int32_t pick = inst == INST_BD ? 0 : (int32_t)(trig_rnd() % (uint32_t)n), t = 0;
        for (; t < L.steps; t++)
            if (kind(t) == 1 + inst && pick-- == 0)
                break;
        const int32_t m = trig_start(t);
        const bool next = _running && (float)(now - _t_step) > 0.5f * _fps;
        const uint32_t step = steps + (next ? 1u : 0u); // the step that is t
        _offset = (t - (int32_t)(step % (uint32_t)L.steps) + L.steps) % L.steps;
        _skip = next ? m : m - 1;
        _rep_left = 0;
        _half = false;
        _rep_n = 0;
        if (!next && _played_n > 0) // the step's 16th is t now (Repeat's group before the next step)
            _played[0] = t;
        _step = t; // (Tape: the 16th the voice plays)
        return;
    }
}

// where the voice is in its loop as played, 0 ... played
static inline float voice_pos(const voice &v)
{
    const float p = (float)v.base + v.t;
    return p >= (float)v.L->played ? p - (float)v.L->played : p;
}

// the tempo from the steps: the mean of the last TEMPO_STEPS intervals. A step 5 % off the mean (the frames make +-1
// of the 117 ... 500 a step has at 255 ... 60 BPM) is another tempo, its interval the new one; a pause (twice the
// mean) or the first step: the firmware's tempo until the next step tells. A reset's interval is not a step's (the
// accent input or the clock's restart, at any time): the tempo stays. Nor is the first one after it, when it is off
// the tempo: the reset came inside a step of the clock, its next step comes earlier (test_qemu: after 5017 samples
// instead of 6000 at 120 BPM, Tape played that step 20 % fast, 2026-12-06); the firmware's tempo until the next step
// tells (the clock's own, also when it restarted at another tempo)
static void tempo_step(uint32_t now, bool reset)
{
    const float d = (float)(now - _t_step);
    if (!reset && _fps > 0.f && fabsf(d - _fps) <= 0.05f * _fps)
    {
        _step_ts[_step_n++ % TEMPO_STEPS] = now;
        const uint32_t k = _step_n - 1 < TEMPO_STEPS - 1 ? _step_n - 1 : TEMPO_STEPS - 1; // intervals, >= 1
        _fps = (float)(now - _step_ts[(_step_n - 1 - k) % TEMPO_STEPS]) / (float)k;
    }
    else if (!reset && !_reset_last && _fps > 0.f && d < 2.f * _fps)
    {
        _step_ts[0] = _t_step, _step_ts[1] = now, _step_n = 2;
        _fps = d;
    }
    else
    {
        _step_ts[0] = now, _step_n = 1;
        if (!reset || _fps <= 0.f)
        {
            const uint32_t bpm = engine_sync::clk_bpm(); // x 100
            _fps = bpm > 0 ? (float)SAMPLE_RATE * 15.f * 100.f / (float)bpm / FRAME_BUFFER_SIZE
                           : (float)engine_sync::samples_per_step() / FRAME_BUFFER_SIZE;
        }
    }
    _t_step = now;
    _reset_last = reset;
}

static uint32_t rnd()
{
    _var_rnd ^= _var_rnd << 13;
    _var_rnd ^= _var_rnd >> 17;
    _var_rnd ^= _var_rnd << 5;
    return _var_rnd;
}

// Var: the step's 16th of the window (Start, Length; pos its own, start its first step) or, with Var's probability,
// another one with an attack (is_hit(): one without, a tail or silence, would be a gap): one at the same place in the
// beat (4 apart: a hit on the beat for one on the beat, an offbeat 16th for one, the groove kept), any other where the
// window has none at that place; the one drawn or the next of them with an attack, none of them with one: its own
static int32_t vary(int32_t pos, int32_t len, int32_t start, float var)
{
    if (len < 2 || var <= 0.f || (float)(rnd() >> 8) * (1.f / 16777216.f) >= var)
        return pos;
    loop_data &L = _ld[_ld_cur];
    const int32_t n = (len - 1 - (pos & 3)) / 4 + 1; // the window's 16ths at pos's place in the beat, pos too
    const bool beat = n > 1;
    const int32_t m = beat ? n - 1 : len - 1; // the others to choose from
    int32_t k = (int32_t)(rnd() % (uint32_t)m);
    for (int32_t i = 0; i < m; i++, k = k + 1 < m ? k + 1 : 0)
    {
        const int32_t c = beat ? (pos & 3) + 4 * (k >= pos >> 2 ? k + 1 : k) : (k >= pos ? k + 1 : k);
        if (is_hit(L, L.map[(start + c) % L.steps]))
            return c;
    }
    return pos;
}

// the voice of the step's 16th (_step), out output samples before the next one starts (the next step; Rep.Len 1/32:
// half a step), prev the 16th the step before played (Tape: on in the recording into this one)
static void play(int32_t prev, float out)
{
    const loop_data &L = _ld[_ld_cur];
    const float out_per_step = _fps * FRAME_BUFFER_SIZE;
    // Rep.Pit: a repeat's semitones (the n-th in a row n times them), octaves; 0 (no repeat) the speed as it was
    int32_t rep_pitch = _rep_pitch; // modulated
    CONSTRAIN(rep_pitch, -12, 12);
    float shift = (float)(rep_pitch * _rep_n) * (1.f / 12.f);
    if (_mode != MODE_TAPE)
    {
        // the 16th at Pitch's speed (0 V its own), a repeat's semitones on it: at most PITCH_MAX either way together
        float cv = engine::cv() + shift;
        CONSTRAIN(cv, -PITCH_MAX, PITCH_MAX);
        const float inc = L.src_inc * exp2f(cv);
        // from its attack (its lead) to the next one's in the recording (the lead of the stored 16th after it, where
        // it goes on into that one): an attack before its 16th is not the end of the 16th before it, which another
        // tempo moves away from the step (a flam)
        const int32_t k = L.map[_step];
        const int32_t lead = lead_of(L, k);
        const int32_t next_lead = L.cont[k] ? lead_of(L, (k + 1) % L.h.slices) : 0;
        const float len = L.src_per_step + (float)(lead - next_lead);
        if (_mode == MODE_BEATS) // its end looped until the next start (the clock stopped: silent after 2 steps)
            voice_start(_step, inc, 2.f * out * inc, lead, len, out * inc - len);
        else // Slice: the slice and the fade-out after it, which plays on into the next stored 16th; where that one
             // does not go on in the recording (cont) or the next attack is there, the fade ends with the slice
            voice_start(_step, inc, L.cont[k] && !next_lead ? len : len - (float)FADE * inc, lead);
        return;
    }

    // Tape: the speed that reaches the next step's 16th with the next step, half the error evened out on the way. A
    // voice goes on in the stored 16ths one after the other: on into a step whose 16th is stored elsewhere (map, a bar
    // played twice) it jumps with a crossfade, as at the loop's start: the voice before fades out playing on. A 16th
    // whose next stored one does not go on in the recording (cont) is played to its end only, its fade-out ending
    // there (as a slice's), and the next step's voice fades in after it: playing on, the voice before had the start of
    // that stored 16th under its fade, a hit of another bar (a tick of 1 ms; 2026-12-05, the Amen's snare of bar 3
    // after bar 2's first beat). The speed the step's (1/32: its second half from the 16th's start again, a jump)
    voice &v = _v[_cur];
    const bool same = v.L == &L; // the voice playing plays this loop (not one before, fading out)
    CONSTRAIN(shift, -PITCH_MAX, PITCH_MAX); // Rep.Pit: the tempo's speed times its semitones (1: no repeat)
    const float speed = exp2f(shift);
    float err = same ? (float)(_step * L.h.slice) - voice_pos(v) : 0.f;
    if (err > 0.5f * L.played)
        err -= L.played;
    else if (err < -0.5f * L.played)
        err += L.played;
    const bool stored_next = prev >= 0 && L.map[_step] == (L.map[prev] + 1) % L.h.slices && L.cont[L.map[prev]];
    const bool ends = !L.cont[L.map[_step]];
    if (same && stored_next && voice_on(v) && v.fade >= 0.f && fabsf(err) < JUMP * L.src_per_step)
    {
        v.inc = (L.src_per_step + 0.5f * err) / out_per_step * speed;
        // the clock stopped: silent 2 steps after its last; ends: what is left of the 16th (it is err behind its start)
        v.left = ends ? L.src_per_step + err - (float)FADE * v.inc : 2.f * L.src_per_step;
    }
    else // the loop's start (Start, Len, a reset), another tempo, the clock (re)started, a 16th stored elsewhere
    {
        const float inc = L.src_per_step / out_per_step * speed;
        voice_start(_step, inc, ends ? L.src_per_step - (float)FADE * inc : 2.f * L.src_per_step);
    }
}

// Repeat: with its probability the steps of a group (Rep.Len: 1, 2 or 4 steps, from a step of the window whose place
// is a multiple of it) play the 16ths of the group before again (1/16: the step before's, a roll; 1/4: a beat
// repeated; 1/32: the first half of the 16th before twice in the step, a roll of 32nds; Rnd: each time one of these
// that may begin there; 100 %: that group on and on, the steps counted on under it, so the loop goes on in its place
// when Repeat comes down), else Var's choice. Only a group that begins with an attack (is_hit(); else the loop plays
// on: at 100 % until a group that does, which is held). Not at a reset (the loop at Start) nor before the steps after
// it or after another loop came make a group. No random number drawn at 0 % nor where no group could be repeated:
// Var's draws as without Repeat there (Rnd: one more for the length where more than one may begin)
static void on_step(uint32_t steps, bool reset)
{
    const bool switched = _want != _loaded;
    if (switched) // another loop: from this step on
        switch_loop(_want);
    const loop_data &L = _ld[_ld_cur];
    const int32_t len = L.steps, start = 0; // the whole loop (Var's window)
    float var = (float)_var * 0.01f, repeat = (float)_repeat * 0.01f;
    CONSTRAIN(var, 0.f, 1.f);
    CONSTRAIN(repeat, 0.f, 1.f);
    const int32_t prev = _step;
    int32_t rep_len = REP_RND - _rep_len;
    CONSTRAIN(rep_len, REP_32, REP_RND);
    if (reset)
        _played_n = _rep_left = _offset = _skip = _rep_n = 0;
    const int32_t pos = (int32_t)((steps + (uint32_t)_offset) % (uint32_t)len); // a trigger's position
    _half = false;
    if (_skip > 0) // a trigger's 16th plays on (trigger()): the voice not started again, the loop on from there after
    {
        _skip--;
        _rep_n = 0;
        _step = pos;
        memmove(&_played[1], &_played[0], sizeof(_played) - sizeof(_played[0]));
        _played[0] = _step;
        _played_n += _played_n < 4 ? 1 : 0;
        return;
    }
    // the lengths that may begin here (a bit each, REP_32 ... REP_4): their group in the steps played since the reset
    // or the loop came, their place a multiple of it, its first 16th with an attack
    uint32_t may = 0;
    for (int32_t r = REP_32; repeat > 0.f && _rep_left == 0 && r <= REP_4; r++)
    {
        const int32_t group = r == REP_32 ? 1 : 1 << (r - REP_16);
        if ((rep_len == r || rep_len == REP_RND) && _played_n >= group && pos % group == 0 &&
            is_hit(_ld[_ld_cur], L.map[_played[group - 1]]))
            may |= 1u << r;
    }
    if (_rep_left > 0) // a repeat's group on
    {
        _step = _rep[_rep_at++];
        _rep_left--;
    }
    else if (may && (float)(rnd() >> 8) * (1.f / 16777216.f) < repeat)
    {
        int32_t r = REP_32, n = 0; // Rnd: the n-th of them, at random
        for (uint32_t m = may; m; m &= m - 1)
            n++;
        n = n > 1 ? (int32_t)(rnd() % (uint32_t)n) : 0;
        for (; !(may & (1u << r)) || n-- > 0; r++)
            ;
        const int32_t group = r == REP_32 ? 1 : 1 << (r - REP_16);
        for (int32_t i = 0; i < group; i++) // the group before, its first step first
            _rep[i] = _played[group - 1 - i];
        _step = _rep[0];
        _rep_at = 1;
        _rep_left = group - 1;
        _half = r == REP_32;
        _rep_n++; // Rep.Pit: one more in a row (a group's steps all at its pitch)
    }
    else
    {
        _step = (start + vary(pos, len, start, var)) % L.steps;
        _rep_n = 0;
    }
    memmove(&_played[1], &_played[0], sizeof(_played) - sizeof(_played[0]));
    _played[0] = _step;
    _played_n += _played_n < 4 ? 1 : 0;
    const float out_per_step = _fps * FRAME_BUFFER_SIZE;
    play(prev, _half ? 0.5f * out_per_step : out_per_step);
}

// the comb on the frame (out: the loop's output and its highs, the left; out_r the right), T a 32nd of the clock's
// beat (FX/Delay: clk_bpm(), without a clock 1/128 s), its changes smoothed as Delay's (a jump over 0.1 s at once). At
// 0 % both are x, the left bit for bit as without it (the lines go on being written: no old ring when it is turned up)
static void comb(float *out, float *out_r)
{
    if (!_comb_line)
    {
        if (out_r)
            memcpy(out_r, out, sizeof(float) * FRAME_BUFFER_SIZE);
        return;
    }
    float g = (float)_comb * 0.01f; // modulated
    CONSTRAIN(g, 0.f, 1.f);
    const uint32_t bpm = engine_sync::clk_bpm(); // x 100
    float t = bpm > 0 ? (float)SAMPLE_RATE * 60.f * 100.f / (float)bpm / 32.f : (float)SAMPLE_RATE / 128.f;
    CONSTRAIN(t, 1.f, (float)(COMB_LEN - 1));
    if (fabsf(t - _comb_t) > SAMPLE_RATE / 10)
        _comb_t = t;
    else
        _comb_t += 0.01f * (t - _comb_t);
    const int32_t n = (int32_t)_comb_t;
    int16_t *line_l = _comb_line, *line_r = _comb_line + COMB_LEN;
    auto clip = [](float v)
    {
        v *= 32768.f;
        CONSTRAIN(v, -32768.f, 32767.f);
        return (int16_t)v;
    };
    for (int i = 0; i < FRAME_BUFFER_SIZE; i++)
    {
        const int32_t k = (_comb_w - n) & (COMB_LEN - 1);
        const float read_l = (float)line_l[k] * (1.f / 32768.f), read_r = (float)line_r[k] * (1.f / 32768.f);
        const float x = out[i];
        const float xf = _comb_hp.Process<stmlib::FILTER_MODE_HIGH_PASS>(
            _comb_lp.Process<stmlib::FILTER_MODE_LOW_PASS>(x)); // Delay: LP, then HP
        line_l[_comb_w] = clip(read_r * g);                // Delay's mem0: (readR + inL * pan * 2) * level
        line_r[_comb_w] = clip((read_l + xf * 2.f) * g);   // mem1: (readL + inR * (1 - pan) * 2) * level
        _comb_w = (_comb_w + 1) & (COMB_LEN - 1);
        out[i] = x + read_l;
        if (out_r)
            out_r[i] = x + read_r;
    }
}

void engine::setup()
{
    // the loops: the data of this app (DRUMS/<name>.loop) and the user's own (<name>.loop, no folder)
    scan("DRUMS");
    scan("");
    for (int i = 0; i < _loop_count; i++)
        _loop_labels[i] = _loops[i].label;
    _loop = find_loop("Amen"); // by default the Amen, else the first by name (Action of the 32 in the repository)
    if (_loop < 0)
        _loop = 0;
    // page 1: Pitch, Loop, Var, Repeat, knobs in two rows; page 2: Mode, Rep.Len as a choice (">": its name and value,
    // no knob, as SEQ/Clock's PPQN), Comb, Rep.Pit; the loop's waveform in a strip under them on both. Var, Repeat and
    // Comb in % (an int of 0 ... 100 with "%%": a knob turned in steps of 5). The loop plays whole (no Start, Length
    // since 2026-12-06). Not a new version for the layout: DRUMS/Breaks is not in the release (a patch of an earlier
    // one loads its values by their places)
    engine::addParam(V_OCT, &_pitch);
    if (_loop_count)
        engine::addParam("@Loop", &_loop, 0, _loop_count - 1, _loop_labels);
    else
        engine::addParam("@Loop", &_loop, 0, 0, _none_label);
    engine::addParam("@Var\n%d%%", &_var, 0, 100);
    engine::addParam("@Repeat\n%d%%", &_repeat, 0, 100);
    engine::addParam("\f@Mode\n%s", &_mode, MODE_BEATS, MODE_TAPE, mode_names);
    engine::addParam(">Rep.Len\n%s", &_rep_len, 0, LEN_OF(rep_len_names) - 1, rep_len_names);
    engine::addParam("@Comb\n%d%%", &_comb, 0, 100);
    engine::addParam("@Rep.Pit\n%d st", &_rep_pitch, -12, 12); // semitones a repeat, each in a row more
    _comb_line = (int16_t *)malloc(2 * COMB_LEN * sizeof(int16_t));
    if (_comb_line)
        memset(_comb_line, 0, 2 * COMB_LEN * sizeof(int16_t));
    _out_r = engine::outputBuffer_f32(OUT_AUDIO_R); // stereo: Comb's ping-pong (outputBuffer<1>() would do it too)
    _comb_lp.Init(); // FX/Delay's Color at 0.5: 20000 Hz and 20 Hz times 100^(2 * 0.5 - 1) = 1
    _comb_hp.Init();
    _comb_lp.set_f<stmlib::FREQUENCY_DIRTY>(20000.f / SAMPLE_RATE);
    _comb_hp.set_f<stmlib::FREQUENCY_DIRTY>(20.f / SAMPLE_RATE);
    engine::setupMultiTrigs(INSTS, inst_names, inst_keys); // a TRIG each on the I/O page, MIDI keys 36, 38, 42
    engine::setPatchStateEx(_state, sizeof(_state));
    // SOFT_LIMIT: the firmware limits the output in the mix (unchanged up to 0.85, 1.0 at 1.3). break_pack.py puts a
    // loop's peak at -1 dBFS (0.89) at its own tempo, but the noise of the highs at another phase and another speed
    // puts up to 2 dB on it (clean-breaks' Rill: 1.00 at 120 BPM, 1.07 at 80, 1.10 at 150), which clipped at the DAC
    engine::setMode(ENGINE_MODE_SOFT_LIMIT);
    if (_loop_count == 0)
        gfx::message("NO LOOPS IN THE FLASH");
    else
        switch_loop(_loop); // its 16ths' kinds measured in process(), not here: loading an engine holds off the audio
}

void engine::process()
{
    float *out = engine::outputBuffer<0>();
    memset(out, 0, sizeof(float) * FRAME_BUFFER_SIZE);
    if (_out_r)
        memset(_out_r, 0, sizeof(float) * FRAME_BUFFER_SIZE);

    const uint32_t now = engine::t();
    const uint32_t steps = engine_sync::steps(); // every frame (it counts the wraps of step())
    if (_loop_count == 0)
        return;
    _want = _loop; // modulated
    CONSTRAIN(_want, 0, _loop_count - 1);
    if (_want != _loaded && !voice_on(_v[0]) && !voice_on(_v[1])) // nothing playing: at once (the display shows it)
        switch_loop(_want);
    if (engine_sync::stepChanged())
    {
        const bool reset = engine_sync::stepReset();
        tempo_step(now, reset);
        on_step(steps, reset);
    }
    else if (_half && (float)(now - _t_step) >= 0.5f * _fps) // Rep.Len 1/32: the 16th again, the step's second half
    {
        _half = false;
        _rep_n++; // its second half a repeat of its own (Rep.Pit)
        play(_step, 0.5f * _fps * FRAME_BUFFER_SIZE);
    }
    _running = _fps > 0.f && (float)(now - _t_step) <= 2.f * _fps + 2.f;
    const uint32_t bits = engine::trig() & ((1u << INSTS) - 1); // after the step's: a trigger with it sets the step
    if (bits)
        trigger(bits, steps, now);
    if (!_cls_ready) // the loop's 16ths' kinds, a few blocks a frame
        measure(8);

    float hf[FRAME_BUFFER_SIZE] = {};
    render(_v[0], out, hf);
    render(_v[1], out, hf);
    const voice &v = _v[_cur]; // the speed of the voice playing: the filters' corners move with it
    const loop_data &L = v.L ? *v.L : _ld[_ld_cur];
    const float speed = v.inc > 0.f ? v.inc / L.src_inc : 1.f;
    if (L.h.hf_step)
        render_hf(out, hf, L, speed);
    comb(out, _out_r);
}

void engine::draw()
{
    constexpr int Y = 56, H = 3; // the strip under the knobs (their labels end at y 51), over the channel bar
    if (_loop_count == 0)
    {
        gfx::drawStringCenter(64, Y - 3, "NO LOOPS IN THE FLASH", 0);
        return;
    }

    // a patch loaded: its loop by name (the number may be another one's when the loops in the flash changed). Here,
    // not in process(), which may not set a parameter (the firmware puts it back after it)
    static int32_t shown = -1;               // the loop the parameters are set for
    static char state_seen[sizeof(_state)]; // _state as draw() set or saw it
    const bool patch = strcmp(_state, state_seen) != 0;
    if (patch)
    {
        const int32_t i = find_loop(_state);
        if (i >= 0)
            _loop = i;
        memcpy(state_seen, _state, sizeof(_state));
    }
    CONSTRAIN(_loop, 0, _loop_count - 1);
    if (_loop != shown)
    {
        snprintf(_state, sizeof(_state), "%s", _loops[_loop].label + 1);
        memcpy(state_seen, _state, sizeof(_state));
        shown = _loop;
    }

    // Mode turned (page 2): what the mode does, for 1.5 s in place of the loop (as the firmware shows a value turned).
    // _mode in draw() is the knob's (the modulation only in process()); a patch's on another page shows nothing
    static int32_t mode_seen = -1;
    static uint32_t mode_until = 0; // engine::t(), 2 kHz
    if (_mode != mode_seen)
    {
        if (mode_seen >= 0 && engine::isParamOnPage(&_mode))
            mode_until = engine::t() + 3000;
        mode_seen = _mode;
    }
    if ((int32_t)(mode_until - engine::t()) > 0 && engine::isParamOnPage(&_mode))
    {
        static const char *what[] = {"AT PITCH, ENDS LOOPED", "AT PITCH, GAPS AFTER", "A RECORD: PITCH = TEMPO"};
        int32_t mode = _mode;
        CONSTRAIN(mode, MODE_BEATS, MODE_TAPE);
        gfx::drawStringCenter(64, Y - 3, what[mode], 0);
        return;
    }

    // the loop playing, on both pages: its peaks over the columns; a cursor where its voice plays (a trigger's 16th
    // too). y 52 ... 59: between the knobs' labels and the channel bar
    const loop_data &L = _ld[_ld_cur];
    constexpr int W = 128;
    for (int x = 0; x < W; x++)
    {
        const int h = L.peaks[x] * H / 127;
        gfx::drawLine(x, Y - h, x, Y + h);
    }
    const voice &v = _v[_cur];
    if (voice_on(v) && v.L == &L)
        gfx::invertRect((int)(voice_pos(v) * W / L.played), Y - H - 1, 2, 2 * H + 2);
    if (!_running && !voice_on(v)) // no clock and no trigger playing
    {
        gfx::clearRect(W / 2 - 28, Y - H - 1, 56, 2 * H + 2);
        gfx::drawStringCenter(W / 2, Y - 3, "NO CLOCK", 0);
    }
}

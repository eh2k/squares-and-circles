// Copyright (C)2024 - E.Heidt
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

#include "../../squares-and-circles-api.h"

ENGINE_INSERT_FX(); // offered as INSERT-FX of a track (the I/O page)

extern "C"
{
#include "../lib/fft/fft4g.h"
#include "../lib/fft/fft4g.c"
}

#include <algorithm>
#include <math.h>

static float apmlitude = 1.f;
static int32_t band = 0;
static const char *sbands[3] = {" 16", " 32", " 64"};

const size_t N = 1024;
// process() fills a block with N/2 windowed sample pairs, draw() transforms it (rdft: 54k instructions). A block takes
// 21.3 ms, a draw() comes every 50 ms: up to 3 blocks wait for it while process() fills the 4th
constexpr int kBlocks = 4;
static float _blocks[kBlocks][N];
static int _fill = 0;   // the block process() fills
static size_t _pos = 0; // its sample pairs
static uint32_t _done = 0;
static volatile uint32_t _seq[kBlocks] = {};  // _done of a complete block
static volatile uint8_t _ready[kBlocks] = {}; // complete, for draw()
static volatile int8_t _busy = -1;            // the block draw() transforms
constexpr int sq_n = 32; // sqrt(N);
int ip[4 + sq_n];        // rdft()'s work area: bitrv2() fills ip[2...] on each call
float magnitudes[N / 2] = {};

// The tables rdft() would make on its first call (makewt(), makect(): the cos/sin of w[0...n/4-1] and the real
// transform's w[n/4...n/2-1]) and the Hann window, 0.5 (1 - cosf(2 pi n / N)): const, in the flash, not 6 KB of
// RAM on every track. Made by that code (lib/fft/fft4g.c, the window's line of before) on a PC with
// -fsingle-precision-constant, printed with %a; the PC's libm may differ from newlib in the last bit of a cos
static const float _w[512] = {
    0x1p+0, 0x0p+0, 0x1.6a09e6p-1, 0x1.6a09e6p-1, 0x1.d906bcp-1, 0x1.87de2cp-2,
    0x1.87de2cp-2, 0x1.d906bcp-1, 0x1.f6297cp-1, 0x1.8f8b84p-3, 0x1.1c73b4p-1, 0x1.a9b662p-1,
    0x1.a9b662p-1, 0x1.1c73b4p-1, 0x1.8f8b84p-3, 0x1.f6297cp-1, 0x1.fd88dap-1, 0x1.917a6cp-4,
    0x1.44cf34p-1, 0x1.8bc806p-1, 0x1.c38b2ep-1, 0x1.e2b5d4p-2, 0x1.294062p-2, 0x1.e9f416p-1,
    0x1.e9f416p-1, 0x1.294062p-2, 0x1.e2b5d4p-2, 0x1.c38b2ep-1, 0x1.8bc806p-1, 0x1.44cf34p-1,
    0x1.917a6cp-4, 0x1.fd88dap-1, 0x1.ff621ep-1, 0x1.91f66p-5, 0x1.57d694p-1, 0x1.7b5df2p-1,
    0x1.ced7bp-1, 0x1.b5d1p-2, 0x1.58f9a8p-2, 0x1.e2121p-1, 0x1.f0a7fp-1, 0x1.f19f9ap-3,
    0x1.07387ap-1, 0x1.b72834p-1, 0x1.9b3e04p-1, 0x1.30ff8p-1, 0x1.2c8106p-3, 0x1.fa7558p-1,
    0x1.fa7558p-1, 0x1.2c8106p-3, 0x1.30ff8p-1, 0x1.9b3e04p-1, 0x1.b72834p-1, 0x1.07387ap-1,
    0x1.f19f9ap-3, 0x1.f0a7fp-1, 0x1.e2121p-1, 0x1.58f9a8p-2, 0x1.b5d1p-2, 0x1.ced7bp-1,
    0x1.7b5df2p-1, 0x1.57d694p-1, 0x1.91f66p-5, 0x1.ff621ep-1, 0x1.ffd886p-1, 0x1.92156p-6,
    0x1.610b76p-1, 0x1.72d084p-1, 0x1.d4134cp-1, 0x1.9ef796p-2, 0x1.708854p-2, 0x1.ddb13cp-1,
    0x1.f38f3ap-1, 0x1.c0b826p-3, 0x1.11eb36p-1, 0x1.b090a6p-1, 0x1.a29a7ap-1, 0x1.26d056p-1,
    0x1.5e2146p-3, 0x1.f8765p-1, 0x1.fc2648p-1, 0x1.f564e6p-4, 0x1.3affa4p-1, 0x1.93a224p-1,
    0x1.bd7c0ap-1, 0x1.f8ba5p-2, 0x1.111d28p-2, 0x1.ed740ep-1, 0x1.e6288ep-1, 0x1.4135cap-2,
    0x1.cc66eap-2, 0x1.c954b2p-1, 0x1.83b0ep-1, 0x1.4e6cacp-1, 0x1.2d520ap-4, 0x1.fe9cdap-1,
    0x1.fe9cdap-1, 0x1.2d520ap-4, 0x1.4e6cacp-1, 0x1.83b0ep-1, 0x1.c954b2p-1, 0x1.cc66eap-2,
    0x1.4135cap-2, 0x1.e6288ep-1, 0x1.ed740ep-1, 0x1.111d28p-2, 0x1.f8ba5p-2, 0x1.bd7c0ap-1,
    0x1.93a224p-1, 0x1.3affa4p-1, 0x1.f564e6p-4, 0x1.fc2648p-1, 0x1.f8765p-1, 0x1.5e2146p-3,
    0x1.26d056p-1, 0x1.a29a7ap-1, 0x1.b090a6p-1, 0x1.11eb36p-1, 0x1.c0b826p-3, 0x1.f38f3ap-1,
    0x1.ddb13cp-1, 0x1.708854p-2, 0x1.9ef796p-2, 0x1.d4134cp-1, 0x1.72d084p-1, 0x1.610b76p-1,
    0x1.92156p-6, 0x1.ffd886p-1, 0x1.fff622p-1, 0x1.921d2p-7, 0x1.659194p-1, 0x1.6e7444p-1,
    0x1.d69618p-1, 0x1.9372a8p-2, 0x1.7c3a94p-2, 0x1.db6526p-1, 0x1.f4e604p-1, 0x1.a82a04p-3,
    0x1.1734d6p-1, 0x1.ad2bcap-1, 0x1.a6309p-1, 0x1.21a79ap-1, 0x1.76dd9ep-3, 0x1.f7599ap-1,
    0x1.fce16p-1, 0x1.c3785cp-4, 0x1.3fed96p-1, 0x1.8fbccap-1, 0x1.c08c42p-1, 0x1.edc194p-2,
    0x1.1d3444p-2, 0x1.ebbd8cp-1, 0x1.e817bap-1, 0x1.35410cp-2, 0x1.d79776p-2, 0x1.c678b4p-1,
    0x1.87c4p-1, 0x1.49a44ap-1, 0x1.5f6d02p-4, 0x1.fe1cbp-1, 0x1.ff0956p-1, 0x1.f656eap-5,
    0x1.53282ap-1, 0x1.7f8ecep-1, 0x1.cc1f1p-1, 0x1.c1249ep-2, 0x1.4d1e26p-2, 0x1.e426a4p-1,
    0x1.ef178ap-1, 0x1.04fb82p-2, 0x1.01cfc8p-1, 0x1.ba5aa6p-1, 0x1.9777fp-1, 0x1.36058ap-1,
    0x1.139f0ep-3, 0x1.fb5798p-1, 0x1.f97f92p-1, 0x1.45576cp-3, 0x1.2bedb4p-1, 0x1.9ef43ep-1,
    0x1.b3e4d4p-1, 0x1.0c9706p-1, 0x1.d935p-3, 0x1.f2253p-1, 0x1.dfeae6p-1, 0x1.64c7dep-2,
    0x1.aa6c84p-2, 0x1.d17e76p-1, 0x1.771e76p-1, 0x1.5c77bcp-1, 0x1.2d8658p-5, 0x1.ffa72ep-1,
    0x1.ffa72ep-1, 0x1.2d8658p-5, 0x1.5c77bcp-1, 0x1.771e76p-1, 0x1.d17e76p-1, 0x1.aa6c84p-2,
    0x1.64c7dep-2, 0x1.dfeae6p-1, 0x1.f2253p-1, 0x1.d935p-3, 0x1.0c9706p-1, 0x1.b3e4d4p-1,
    0x1.9ef43ep-1, 0x1.2bedb4p-1, 0x1.45576cp-3, 0x1.f97f92p-1, 0x1.fb5798p-1, 0x1.139f0ep-3,
    0x1.36058ap-1, 0x1.9777fp-1, 0x1.ba5aa6p-1, 0x1.01cfc8p-1, 0x1.04fb82p-2, 0x1.ef178ap-1,
    0x1.e426a4p-1, 0x1.4d1e26p-2, 0x1.c1249ep-2, 0x1.cc1f1p-1, 0x1.7f8ecep-1, 0x1.53282ap-1,
    0x1.f656eap-5, 0x1.ff0956p-1, 0x1.fe1cbp-1, 0x1.5f6d02p-4, 0x1.49a44ap-1, 0x1.87c4p-1,
    0x1.c678b4p-1, 0x1.d79776p-2, 0x1.35410cp-2, 0x1.e817bap-1, 0x1.ebbd8cp-1, 0x1.1d3444p-2,
    0x1.edc194p-2, 0x1.c08c42p-1, 0x1.8fbccap-1, 0x1.3fed96p-1, 0x1.c3785cp-4, 0x1.fce16p-1,
    0x1.f7599ap-1, 0x1.76dd9ep-3, 0x1.21a79ap-1, 0x1.a6309p-1, 0x1.ad2bcap-1, 0x1.1734d6p-1,
    0x1.a82a04p-3, 0x1.f4e604p-1, 0x1.db6526p-1, 0x1.7c3a94p-2, 0x1.9372a8p-2, 0x1.d69618p-1,
    0x1.6e7444p-1, 0x1.659194p-1, 0x1.921d2p-7, 0x1.fff622p-1, 0x1.6a09e6p-1, 0x1.fffd88p-2,
    0x1.fff622p-2, 0x1.ffe9ccp-2, 0x1.ffd886p-2, 0x1.ffc252p-2, 0x1.ffa72ep-2, 0x1.ff871ep-2,
    0x1.ff621ep-2, 0x1.ff383p-2, 0x1.ff0956p-2, 0x1.fed58ep-2, 0x1.fe9cdap-2, 0x1.fe5f3ap-2,
    0x1.fe1cbp-2, 0x1.fdd53ap-2, 0x1.fd88dap-2, 0x1.fd3792p-2, 0x1.fce16p-2, 0x1.fc8646p-2,
    0x1.fc2648p-2, 0x1.fbc162p-2, 0x1.fb5798p-2, 0x1.fae8e8p-2, 0x1.fa7558p-2, 0x1.f9fce6p-2,
    0x1.f97f92p-2, 0x1.f8fd6p-2, 0x1.f8765p-2, 0x1.f7ea62p-2, 0x1.f7599ap-2, 0x1.f6c3f8p-2,
    0x1.f6297cp-2, 0x1.f58a2cp-2, 0x1.f4e604p-2, 0x1.f43d08p-2, 0x1.f38f3ap-2, 0x1.f2dc9cp-2,
    0x1.f2253p-2, 0x1.f168f6p-2, 0x1.f0a7fp-2, 0x1.efe22p-2, 0x1.ef178ap-2, 0x1.ee482ep-2,
    0x1.ed740ep-2, 0x1.ec9b2ep-2, 0x1.ebbd8cp-2, 0x1.eadb2ep-2, 0x1.e9f416p-2, 0x1.e90844p-2,
    0x1.e817bap-2, 0x1.e7227ep-2, 0x1.e6288ep-2, 0x1.e529fp-2, 0x1.e426a4p-2, 0x1.e31eaep-2,
    0x1.e2121p-2, 0x1.e100ccp-2, 0x1.dfeae6p-2, 0x1.ded06p-2, 0x1.ddb13cp-2, 0x1.dc8d7cp-2,
    0x1.db6526p-2, 0x1.da383ap-2, 0x1.d906bcp-2, 0x1.d7d0bp-2, 0x1.d69618p-2, 0x1.d556f6p-2,
    0x1.d4134cp-2, 0x1.d2cb22p-2, 0x1.d17e76p-2, 0x1.d02d5p-2, 0x1.ced7bp-2, 0x1.cd7d98p-2,
    0x1.cc1f1p-2, 0x1.cabc16p-2, 0x1.c954b2p-2, 0x1.c7e8e6p-2, 0x1.c678b4p-2, 0x1.c5042p-2,
    0x1.c38b2ep-2, 0x1.c20de4p-2, 0x1.c08c42p-2, 0x1.bf064ep-2, 0x1.bd7c0ap-2, 0x1.bbed7cp-2,
    0x1.ba5aa6p-2, 0x1.b8c38cp-2, 0x1.b72834p-2, 0x1.b588ap-2, 0x1.b3e4d4p-2, 0x1.b23cd4p-2,
    0x1.b090a6p-2, 0x1.aee04cp-2, 0x1.ad2bcap-2, 0x1.ab7324p-2, 0x1.a9b662p-2, 0x1.a7f584p-2,
    0x1.a63092p-2, 0x1.a4678cp-2, 0x1.a29a7ap-2, 0x1.a0c95ep-2, 0x1.9ef43ep-2, 0x1.9d1b2p-2,
    0x1.9b3e04p-2, 0x1.995cf2p-2, 0x1.9777fp-2, 0x1.958efep-2, 0x1.93a224p-2, 0x1.91b168p-2,
    0x1.8fbccap-2, 0x1.8dc452p-2, 0x1.8bc806p-2, 0x1.89c7eap-2, 0x1.87c4p-2, 0x1.85bc5p-2,
    0x1.83b0ep-2, 0x1.81a1b4p-2, 0x1.7f8ecep-2, 0x1.7d7836p-2, 0x1.7b5df2p-2, 0x1.794006p-2,
    0x1.771e76p-2, 0x1.74f948p-2, 0x1.72d084p-2, 0x1.70a42ap-2, 0x1.6e7444p-2, 0x1.6c40d8p-2,
    0x1.6a09e6p-2, 0x1.67cf78p-2, 0x1.659194p-2, 0x1.63503ap-2, 0x1.610b76p-2, 0x1.5ec34ap-2,
    0x1.5c77bcp-2, 0x1.5a28d4p-2, 0x1.57d694p-2, 0x1.558104p-2, 0x1.53282ap-2, 0x1.50cc0ap-2,
    0x1.4e6cacp-2, 0x1.4c0a16p-2, 0x1.49a44ap-2, 0x1.473b52p-2, 0x1.44cf34p-2, 0x1.425ff2p-2,
    0x1.3fed96p-2, 0x1.3d7824p-2, 0x1.3affa4p-2, 0x1.388418p-2, 0x1.36058ap-2, 0x1.338402p-2,
    0x1.30ff8p-2, 0x1.2e780ep-2, 0x1.2bedb4p-2, 0x1.296074p-2, 0x1.26d056p-2, 0x1.243d6p-2,
    0x1.21a79ap-2, 0x1.1f0f0ap-2, 0x1.1c73b4p-2, 0x1.19d5a2p-2, 0x1.1734d6p-2, 0x1.14915cp-2,
    0x1.11eb34p-2, 0x1.0f426cp-2, 0x1.0c9706p-2, 0x1.09e908p-2, 0x1.07387ap-2, 0x1.048564p-2,
    0x1.01cfc8p-2, 0x1.fe2f64p-3, 0x1.f8ba5p-3, 0x1.f3405ap-3, 0x1.edc194p-3, 0x1.e83e1p-3,
    0x1.e2b5d4p-3, 0x1.dd28f2p-3, 0x1.d79776p-3, 0x1.d2016ep-3, 0x1.cc66eap-3, 0x1.c6c7f6p-3,
    0x1.c1249ep-3, 0x1.bb7cf4p-3, 0x1.b5d1p-3, 0x1.b020d8p-3, 0x1.aa6c84p-3, 0x1.a4b414p-3,
    0x1.9ef796p-3, 0x1.993716p-3, 0x1.9372a8p-3, 0x1.8daa52p-3, 0x1.87de2cp-3, 0x1.820e3cp-3,
    0x1.7c3a94p-3, 0x1.766342p-3, 0x1.708854p-3, 0x1.6aa9d8p-3, 0x1.64c7dep-3, 0x1.5ee274p-3,
    0x1.58f9a8p-3, 0x1.530d88p-3, 0x1.4d1e26p-3, 0x1.472b8ap-3, 0x1.4135cap-3, 0x1.3b3cf2p-3,
    0x1.35410cp-3, 0x1.2f422ep-3, 0x1.294064p-3, 0x1.233bbcp-3, 0x1.1d3444p-3, 0x1.172a0ep-3,
    0x1.111d28p-3, 0x1.0b0d9ep-3, 0x1.04fb82p-3, 0x1.fdcdc2p-4, 0x1.f19f9ap-4, 0x1.e56ca4p-4,
    0x1.d935p-4, 0x1.ccf8ccp-4, 0x1.c0b826p-4, 0x1.b4733p-4, 0x1.a82a04p-4, 0x1.9bdccp-4,
    0x1.8f8b84p-4, 0x1.83367p-4, 0x1.76dd9ep-4, 0x1.6a813p-4, 0x1.5e2146p-4, 0x1.51bdfap-4,
    0x1.45576cp-4, 0x1.38edbcp-4, 0x1.2c8106p-4, 0x1.20116ep-4, 0x1.139f0ep-4, 0x1.072a06p-4,
    0x1.f564e6p-5, 0x1.dc70eep-5, 0x1.c3785cp-5, 0x1.aa7b74p-5, 0x1.917a6cp-5, 0x1.787586p-5,
    0x1.5f6d02p-5, 0x1.466118p-5, 0x1.2d520ap-5, 0x1.144014p-5, 0x1.f656eap-6, 0x1.c428d2p-6,
    0x1.91f66p-6, 0x1.5fc00ep-6, 0x1.2d8658p-6, 0x1.f69374p-7, 0x1.92156p-7, 0x1.2d936cp-7,
    0x1.921d2p-8, 0x1.921f1p-9,
};
static const float _window[1024] = {
    0x0p+0, 0x1.3cp-17, 0x1.3bcp-15, 0x1.634p-14, 0x1.3bdp-13, 0x1.ed7p-13,
    0x1.6348p-12, 0x1.e388p-12, 0x1.3bc4p-11, 0x1.8fap-11, 0x1.ed54p-11, 0x1.2a72p-10,
    0x1.6326p-10, 0x1.a0c6p-10, 0x1.e35p-10, 0x1.1563p-9, 0x1.3b93p-9, 0x1.6437p-9,
    0x1.8f5p-9, 0x1.bcddp-9, 0x1.ecdcp-9, 0x1.0fa78p-8, 0x1.2a1ap-8, 0x1.45c6p-8,
    0x1.62aap-8, 0x1.80c68p-8, 0x1.a01b8p-8, 0x1.c0a8p-8, 0x1.e26cp-8, 0x1.02b3cp-7,
    0x1.14cccp-7, 0x1.2781p-7, 0x1.3ad08p-7, 0x1.4eba8p-7, 0x1.633f8p-7, 0x1.785fp-7,
    0x1.8e18cp-7, 0x1.a46c8p-7, 0x1.bb5ap-7, 0x1.d2e14p-7, 0x1.eb02p-7, 0x1.01dep-6,
    0x1.0e876p-6, 0x1.1b7d2p-6, 0x1.28bf2p-6, 0x1.364d2p-6, 0x1.44274p-6, 0x1.524d2p-6,
    0x1.60beap-6, 0x1.6f7bcp-6, 0x1.7e846p-6, 0x1.8dd82p-6, 0x1.9d772p-6, 0x1.ad61p-6,
    0x1.bd95cp-6, 0x1.ce152p-6, 0x1.dedfp-6, 0x1.eff34p-6, 0x1.00a8dp-5, 0x1.097dp-5,
    0x1.12762p-5, 0x1.1b942p-5, 0x1.24d6dp-5, 0x1.2e3e3p-5, 0x1.37ca2p-5, 0x1.417a8p-5,
    0x1.4b4f4p-5, 0x1.55485p-5, 0x1.5f65ap-5, 0x1.69a6fp-5, 0x1.740c5p-5, 0x1.7e958p-5,
    0x1.89428p-5, 0x1.94134p-5, 0x1.9f078p-5, 0x1.aa1f5p-5, 0x1.b55a7p-5, 0x1.c0b8dp-5,
    0x1.cc3a6p-5, 0x1.d7dfp-5, 0x1.e3a69p-5, 0x1.ef90ep-5, 0x1.fb9dfp-5, 0x1.03e6c8p-4,
    0x1.0a0fd8p-4, 0x1.104a1p-4, 0x1.169568p-4, 0x1.1cf1dp-4, 0x1.235f3p-4, 0x1.29dd8p-4,
    0x1.306cbp-4, 0x1.370cbp-4, 0x1.3dbd68p-4, 0x1.447edp-4, 0x1.4b50d8p-4, 0x1.52337p-4,
    0x1.592678p-4, 0x1.6029fp-4, 0x1.673db8p-4, 0x1.6e61dp-4, 0x1.759618p-4, 0x1.7cda88p-4,
    0x1.842f08p-4, 0x1.8b938p-4, 0x1.9307fp-4, 0x1.9a8c38p-4, 0x1.a2204p-4, 0x1.a9c408p-4,
    0x1.b1777p-4, 0x1.b93a6p-4, 0x1.c10cd8p-4, 0x1.c8eeb8p-4, 0x1.d0dfe8p-4, 0x1.d8e058p-4,
    0x1.e0fp-4, 0x1.e90ecp-4, 0x1.f13c8p-4, 0x1.f9793p-4, 0x1.00e264p-3, 0x1.050f94p-3,
    0x1.09441cp-3, 0x1.0d7ff4p-3, 0x1.11c314p-3, 0x1.160d7p-3, 0x1.1a5ef8p-3, 0x1.1eb7acp-3,
    0x1.231778p-3, 0x1.277e5p-3, 0x1.2bec34p-3, 0x1.30611p-3, 0x1.34dcdcp-3, 0x1.395f8cp-3,
    0x1.3de918p-3, 0x1.42797p-3, 0x1.471088p-3, 0x1.4bae5cp-3, 0x1.5052dcp-3, 0x1.54fdf8p-3,
    0x1.59afbp-3, 0x1.5e67ecp-3, 0x1.6326acp-3, 0x1.67ebd8p-3, 0x1.6cb76cp-3, 0x1.71896p-3,
    0x1.76619cp-3, 0x1.7b401cp-3, 0x1.8024d8p-3, 0x1.850fbcp-3, 0x1.8a00bcp-3, 0x1.8ef7dp-3,
    0x1.93f4ecp-3, 0x1.98f8p-3, 0x1.9e01p-3, 0x1.a30fe4p-3, 0x1.a8249cp-3, 0x1.ad3f1cp-3,
    0x1.b25f58p-3, 0x1.b78544p-3, 0x1.bcb0ccp-3, 0x1.c1e1fp-3, 0x1.c7189cp-3, 0x1.cc54cp-3,
    0x1.d19654p-3, 0x1.d6dd48p-3, 0x1.dc2994p-3, 0x1.e17b28p-3, 0x1.e6d1f8p-3, 0x1.ec2df4p-3,
    0x1.f18f1p-3, 0x1.f6f54p-3, 0x1.fc606cp-3, 0x1.00e84ep-2, 0x1.03a2dap-2, 0x1.065fd4p-2,
    0x1.091f38p-2, 0x1.0be0fcp-2, 0x1.0ea518p-2, 0x1.116b88p-2, 0x1.143444p-2, 0x1.16ff48p-2,
    0x1.19cc8cp-2, 0x1.1c9c08p-2, 0x1.1f6db4p-2, 0x1.224188p-2, 0x1.25178p-2, 0x1.27ef94p-2,
    0x1.2ac9cp-2, 0x1.2da5f8p-2, 0x1.308438p-2, 0x1.336478p-2, 0x1.3646bp-2, 0x1.392ad6p-2,
    0x1.3c10ecp-2, 0x1.3ef8e4p-2, 0x1.41e2b8p-2, 0x1.44ce6p-2, 0x1.47bbd8p-2, 0x1.4aab18p-2,
    0x1.4d9c1p-2, 0x1.508ec6p-2, 0x1.53832cp-2, 0x1.56793cp-2, 0x1.5970fp-2, 0x1.5c6a3cp-2,
    0x1.5f651ep-2, 0x1.626188p-2, 0x1.655f7ap-2, 0x1.685eeap-2, 0x1.6b5fdp-2, 0x1.6e6224p-2,
    0x1.7165ep-2, 0x1.746afcp-2, 0x1.77716cp-2, 0x1.7a7932p-2, 0x1.7d824p-2, 0x1.808c9p-2,
    0x1.83981cp-2, 0x1.86a4dap-2, 0x1.89b2cp-2, 0x1.8cc1ccp-2, 0x1.8fd1f6p-2, 0x1.92e334p-2,
    0x1.95f58p-2, 0x1.9908d2p-2, 0x1.9c1d22p-2, 0x1.9f3264p-2, 0x1.a24898p-2, 0x1.a55fb4p-2,
    0x1.a877bp-2, 0x1.ab9084p-2, 0x1.aeaa28p-2, 0x1.b1c494p-2, 0x1.b4dfbep-2, 0x1.b7fba4p-2,
    0x1.bb183ep-2, 0x1.be358p-2, 0x1.c15364p-2, 0x1.c471e4p-2, 0x1.c790f8p-2, 0x1.cab092p-2,
    0x1.cdd0b2p-2, 0x1.d0f15p-2, 0x1.d41262p-2, 0x1.d733ep-2, 0x1.da55c2p-2, 0x1.dd78p-2,
    0x1.e09a92p-2, 0x1.e3bd74p-2, 0x1.e6e09ap-2, 0x1.ea04p-2, 0x1.ed279cp-2, 0x1.f04b66p-2,
    0x1.f36f58p-2, 0x1.f69364p-2, 0x1.f9b78cp-2, 0x1.fcdbc2p-2, 0x1p-1, 0x1.01922p-1,
    0x1.03243cp-1, 0x1.04b65p-1, 0x1.064856p-1, 0x1.07da4ep-1, 0x1.096c34p-1, 0x1.0afe02p-1,
    0x1.0c8fb4p-1, 0x1.0e2148p-1, 0x1.0fb2b8p-1, 0x1.114402p-1, 0x1.12d52p-1, 0x1.146612p-1,
    0x1.15f6dp-1, 0x1.17875ap-1, 0x1.1917a8p-1, 0x1.1aa7b8p-1, 0x1.1c3786p-1, 0x1.1dc71p-1,
    0x1.1f564ep-1, 0x1.20e542p-1, 0x1.2273e2p-1, 0x1.24023p-1, 0x1.259022p-1, 0x1.271db8p-1,
    0x1.28aaeep-1, 0x1.2a37cp-1, 0x1.2bc42ap-1, 0x1.2d5028p-1, 0x1.2edbb6p-1, 0x1.3066dp-1,
    0x1.31f17p-1, 0x1.337b98p-1, 0x1.35054p-1, 0x1.368e66p-1, 0x1.381706p-1, 0x1.399f1cp-1,
    0x1.3b26a2p-1, 0x1.3cad94p-1, 0x1.3e33f4p-1, 0x1.3fb9b8p-1, 0x1.413eep-1, 0x1.42c368p-1,
    0x1.44474cp-1, 0x1.45ca84p-1, 0x1.474d1p-1, 0x1.48cefp-1, 0x1.4a501ap-1, 0x1.4bd08cp-1,
    0x1.4d5044p-1, 0x1.4ecf3ep-1, 0x1.504d72p-1, 0x1.51cae4p-1, 0x1.53478ap-1, 0x1.54c364p-1,
    0x1.563e6cp-1, 0x1.57b89ep-1, 0x1.5931f8p-1, 0x1.5aaa76p-1, 0x1.5c2214p-1, 0x1.5d98dp-1,
    0x1.5f0ea6p-1, 0x1.60839p-1, 0x1.61f78cp-1, 0x1.636a96p-1, 0x1.64dcaap-1, 0x1.664dc6p-1,
    0x1.67bde6p-1, 0x1.692d06p-1, 0x1.6a9b2p-1, 0x1.6c0834p-1, 0x1.6d744p-1, 0x1.6edf3cp-1,
    0x1.704928p-1, 0x1.71b1fep-1, 0x1.7319bcp-1, 0x1.74805cp-1, 0x1.75e5dep-1, 0x1.774a3ep-1,
    0x1.78ad76p-1, 0x1.7a0f86p-1, 0x1.7b7068p-1, 0x1.7cd018p-1, 0x1.7e2e94p-1, 0x1.7f8bd8p-1,
    0x1.80e7e4p-1, 0x1.8242bp-1, 0x1.839c3cp-1, 0x1.84f484p-1, 0x1.864b84p-1, 0x1.87a138p-1,
    0x1.88f59cp-1, 0x1.8a48bp-1, 0x1.8b9a6cp-1, 0x1.8cead2p-1, 0x1.8e39dcp-1, 0x1.8f8784p-1,
    0x1.90d3ccp-1, 0x1.921ebp-1, 0x1.93682ap-1, 0x1.94b038p-1, 0x1.95f6dap-1, 0x1.973c08p-1,
    0x1.987fcp-1, 0x1.99c202p-1, 0x1.9b02c8p-1, 0x1.9c420ep-1, 0x1.9d7fd4p-1, 0x1.9ebc14p-1,
    0x1.9ff6ccp-1, 0x1.a12ff8p-1, 0x1.a26798p-1, 0x1.a39da8p-1, 0x1.a4d224p-1, 0x1.a6050ap-1,
    0x1.a73656p-1, 0x1.a86606p-1, 0x1.a99416p-1, 0x1.aac084p-1, 0x1.abeb4cp-1, 0x1.ad146cp-1,
    0x1.ae3bep-1, 0x1.af61a8p-1, 0x1.b085bcp-1, 0x1.b1a81cp-1, 0x1.b2c8c8p-1, 0x1.b3e7bcp-1,
    0x1.b504f4p-1, 0x1.b6206cp-1, 0x1.b73a24p-1, 0x1.b85216p-1, 0x1.b96844p-1, 0x1.ba7ca4p-1,
    0x1.bb8f3cp-1, 0x1.bca004p-1, 0x1.bdaefcp-1, 0x1.bebc1cp-1, 0x1.bfc768p-1, 0x1.c0d0d8p-1,
    0x1.c1d87p-1, 0x1.c2de28p-1, 0x1.c3e2p-1, 0x1.c4e3f4p-1, 0x1.c5e404p-1, 0x1.c6e22ap-1,
    0x1.c7de66p-1, 0x1.c8d8b4p-1, 0x1.c9d114p-1, 0x1.cac78p-1, 0x1.cbbbf8p-1, 0x1.ccae7cp-1,
    0x1.cd9f04p-1, 0x1.ce8d9p-1, 0x1.cf7a2p-1, 0x1.d064bp-1, 0x1.d14d3cp-1, 0x1.d233c8p-1,
    0x1.d31848p-1, 0x1.d3fac4p-1, 0x1.d4db32p-1, 0x1.d5b994p-1, 0x1.d695e6p-1, 0x1.d77028p-1,
    0x1.d84854p-1, 0x1.d91e6cp-1, 0x1.d9f26cp-1, 0x1.dac45p-1, 0x1.db941ap-1, 0x1.dc61c8p-1,
    0x1.dd2d54p-1, 0x1.ddf6bep-1, 0x1.debe06p-1, 0x1.df8328p-1, 0x1.e04622p-1, 0x1.e106f4p-1,
    0x1.e1c598p-1, 0x1.e2821p-1, 0x1.e33c5cp-1, 0x1.e3f474p-1, 0x1.e4aa58p-1, 0x1.e55e0cp-1,
    0x1.e60f88p-1, 0x1.e6beccp-1, 0x1.e76bd8p-1, 0x1.e816a8p-1, 0x1.e8bf3cp-1, 0x1.e96592p-1,
    0x1.ea09a8p-1, 0x1.eaab7cp-1, 0x1.eb4b0cp-1, 0x1.ebe858p-1, 0x1.ec836p-1, 0x1.ed1c1ep-1,
    0x1.edb294p-1, 0x1.ee46bep-1, 0x1.eed89ep-1, 0x1.ef683p-1, 0x1.eff574p-1, 0x1.f08068p-1,
    0x1.f10908p-1, 0x1.f18f58p-1, 0x1.f21354p-1, 0x1.f294f8p-1, 0x1.f31448p-1, 0x1.f3914p-1,
    0x1.f40bdep-1, 0x1.f48424p-1, 0x1.f4fa0cp-1, 0x1.f56d98p-1, 0x1.f5dec6p-1, 0x1.f64d98p-1,
    0x1.f6ba08p-1, 0x1.f72418p-1, 0x1.f78bc4p-1, 0x1.f7f11p-1, 0x1.f853f8p-1, 0x1.f8b47cp-1,
    0x1.f91298p-1, 0x1.f96e5p-1, 0x1.f9c79ep-1, 0x1.fa1e84p-1, 0x1.fa7302p-1, 0x1.fac516p-1,
    0x1.fb14cp-1, 0x1.fb61fcp-1, 0x1.fbacccp-1, 0x1.fbf53p-1, 0x1.fc3b28p-1, 0x1.fc7ebp-1,
    0x1.fcbfc8p-1, 0x1.fcfe74p-1, 0x1.fd3aacp-1, 0x1.fd7474p-1, 0x1.fdabccp-1, 0x1.fde0bp-1,
    0x1.fe1324p-1, 0x1.fe4324p-1, 0x1.fe70bp-1, 0x1.fe9bc8p-1, 0x1.fec46cp-1, 0x1.feea9cp-1,
    0x1.ff0e58p-1, 0x1.ff2f9ep-1, 0x1.ff4e6ep-1, 0x1.ff6ac8p-1, 0x1.ff84acp-1, 0x1.ff9c18p-1,
    0x1.ffb11p-1, 0x1.ffc39p-1, 0x1.ffd398p-1, 0x1.ffe128p-1, 0x1.ffec44p-1, 0x1.fff4e6p-1,
    0x1.fffb1p-1, 0x1.fffec4p-1, 0x1p+0, 0x1.fffec4p-1, 0x1.fffb1p-1, 0x1.fff4e6p-1,
    0x1.ffec44p-1, 0x1.ffe128p-1, 0x1.ffd398p-1, 0x1.ffc39p-1, 0x1.ffb11p-1, 0x1.ff9c18p-1,
    0x1.ff84acp-1, 0x1.ff6ac8p-1, 0x1.ff4e6cp-1, 0x1.ff2f9cp-1, 0x1.ff0e58p-1, 0x1.feea9cp-1,
    0x1.fec46cp-1, 0x1.fe9bc8p-1, 0x1.fe70bp-1, 0x1.fe4324p-1, 0x1.fe1324p-1, 0x1.fde0bp-1,
    0x1.fdabccp-1, 0x1.fd7474p-1, 0x1.fd3aacp-1, 0x1.fcfe74p-1, 0x1.fcbfc8p-1, 0x1.fc7ebp-1,
    0x1.fc3b28p-1, 0x1.fbf53p-1, 0x1.fbacccp-1, 0x1.fb61fcp-1, 0x1.fb14bep-1, 0x1.fac514p-1,
    0x1.fa73p-1, 0x1.fa1e84p-1, 0x1.f9c79cp-1, 0x1.f96e4ep-1, 0x1.f91298p-1, 0x1.f8b47ap-1,
    0x1.f853f8p-1, 0x1.f7f11p-1, 0x1.f78bc4p-1, 0x1.f72418p-1, 0x1.f6ba08p-1, 0x1.f64d96p-1,
    0x1.f5dec4p-1, 0x1.f56d96p-1, 0x1.f4fa0ap-1, 0x1.f48422p-1, 0x1.f40bdcp-1, 0x1.f3914p-1,
    0x1.f31448p-1, 0x1.f294f8p-1, 0x1.f21352p-1, 0x1.f18f58p-1, 0x1.f10908p-1, 0x1.f08066p-1,
    0x1.eff572p-1, 0x1.ef683p-1, 0x1.eed89cp-1, 0x1.ee46bcp-1, 0x1.edb292p-1, 0x1.ed1c1cp-1,
    0x1.ec835ep-1, 0x1.ebe858p-1, 0x1.eb4b0cp-1, 0x1.eaab7ap-1, 0x1.ea09a6p-1, 0x1.e9659p-1,
    0x1.e8bf3cp-1, 0x1.e816a8p-1, 0x1.e76bd8p-1, 0x1.e6beccp-1, 0x1.e60f86p-1, 0x1.e55e0ap-1,
    0x1.e4aa58p-1, 0x1.e3f474p-1, 0x1.e33c5ap-1, 0x1.e2821p-1, 0x1.e1c598p-1, 0x1.e106fp-1,
    0x1.e0462p-1, 0x1.df8326p-1, 0x1.debe04p-1, 0x1.ddf6bcp-1, 0x1.dd2d52p-1, 0x1.dc61c4p-1,
    0x1.db9418p-1, 0x1.dac44ep-1, 0x1.d9f26ap-1, 0x1.d91e6ap-1, 0x1.d84854p-1, 0x1.d77024p-1,
    0x1.d695e4p-1, 0x1.d5b992p-1, 0x1.d4db3p-1, 0x1.d3fac2p-1, 0x1.d31848p-1, 0x1.d233c4p-1,
    0x1.d14d3cp-1, 0x1.d064aep-1, 0x1.cf7a1ep-1, 0x1.ce8d8ep-1, 0x1.cd9f02p-1, 0x1.ccae78p-1,
    0x1.cbbbf8p-1, 0x1.cac78p-1, 0x1.c9d112p-1, 0x1.c8d8b4p-1, 0x1.c7de64p-1, 0x1.c6e228p-1,
    0x1.c5e402p-1, 0x1.c4e3f4p-1, 0x1.c3e2p-1, 0x1.c2de28p-1, 0x1.c1d86ep-1, 0x1.c0d0d8p-1,
    0x1.bfc768p-1, 0x1.bebc1cp-1, 0x1.bdaef8p-1, 0x1.bca002p-1, 0x1.bb8f3ap-1, 0x1.ba7ca4p-1,
    0x1.b9684p-1, 0x1.b85214p-1, 0x1.b73a2p-1, 0x1.b6206ap-1, 0x1.b504fp-1, 0x1.b3e7bap-1,
    0x1.b2c8c8p-1, 0x1.b1a81ap-1, 0x1.b085bcp-1, 0x1.af61a4p-1, 0x1.ae3bdep-1, 0x1.ad1468p-1,
    0x1.abeb48p-1, 0x1.aac08p-1, 0x1.a99414p-1, 0x1.a86604p-1, 0x1.a73658p-1, 0x1.a6050cp-1,
    0x1.a4d226p-1, 0x1.a39daap-1, 0x1.a2679ap-1, 0x1.a12ff8p-1, 0x1.9ff6ccp-1, 0x1.9ebc1p-1,
    0x1.9d7fdp-1, 0x1.9c420cp-1, 0x1.9b02c4p-1, 0x1.99c2p-1, 0x1.987fbep-1, 0x1.973c04p-1,
    0x1.95f6d8p-1, 0x1.94b038p-1, 0x1.936828p-1, 0x1.921eacp-1, 0x1.90d3cap-1, 0x1.8f878p-1,
    0x1.8e39d6p-1, 0x1.8ceaccp-1, 0x1.8b9a68p-1, 0x1.8a48a8p-1, 0x1.88f596p-1, 0x1.87a13p-1,
    0x1.864b7cp-1, 0x1.84f484p-1, 0x1.839c3ep-1, 0x1.8242b2p-1, 0x1.80e7e4p-1, 0x1.7f8bdap-1,
    0x1.7e2e94p-1, 0x1.7cd016p-1, 0x1.7b7064p-1, 0x1.7a0f84p-1, 0x1.78ad74p-1, 0x1.774a3cp-1,
    0x1.75e5dcp-1, 0x1.74805ap-1, 0x1.7319b8p-1, 0x1.71b1fcp-1, 0x1.704924p-1, 0x1.6edf3ap-1,
    0x1.6d743ep-1, 0x1.6c0832p-1, 0x1.6a9b1ep-1, 0x1.692dp-1, 0x1.67bdep-1, 0x1.664dc2p-1,
    0x1.64dca4p-1, 0x1.636a9p-1, 0x1.61f786p-1, 0x1.60838ap-1, 0x1.5f0ea6p-1, 0x1.5d98d2p-1,
    0x1.5c2216p-1, 0x1.5aaa78p-1, 0x1.5931f8p-1, 0x1.57b89ep-1, 0x1.563e6ap-1, 0x1.54c362p-1,
    0x1.534788p-1, 0x1.51cae2p-1, 0x1.504d72p-1, 0x1.4ecf3ap-1, 0x1.4d5042p-1, 0x1.4bd08ap-1,
    0x1.4a5016p-1, 0x1.48ceecp-1, 0x1.474d0ep-1, 0x1.45ca8p-1, 0x1.444746p-1, 0x1.42c364p-1,
    0x1.413edcp-1, 0x1.3fb9b4p-1, 0x1.3e33eep-1, 0x1.3cad9p-1, 0x1.3b269ap-1, 0x1.399f14p-1,
    0x1.3817p-1, 0x1.368e6p-1, 0x1.350542p-1, 0x1.337b9ap-1, 0x1.31f172p-1, 0x1.3066cep-1,
    0x1.2edbb4p-1, 0x1.2d5026p-1, 0x1.2bc428p-1, 0x1.2a37bep-1, 0x1.28aaecp-1, 0x1.271db6p-1,
    0x1.25902p-1, 0x1.24022cp-1, 0x1.2273ep-1, 0x1.20e53ep-1, 0x1.1f564cp-1, 0x1.1dc70cp-1,
    0x1.1c3782p-1, 0x1.1aa7b4p-1, 0x1.1917a4p-1, 0x1.178754p-1, 0x1.15f6ccp-1, 0x1.14660ep-1,
    0x1.12d51cp-1, 0x1.1143fcp-1, 0x1.0fb2b2p-1, 0x1.0e214p-1, 0x1.0c8faep-1, 0x1.0afdfap-1,
    0x1.096c34p-1, 0x1.07da5p-1, 0x1.064856p-1, 0x1.04b64ep-1, 0x1.03243ap-1, 0x1.01922p-1,
    0x1p-1, 0x1.fcdbcp-2, 0x1.f9b78ap-2, 0x1.f69362p-2, 0x1.f36f52p-2, 0x1.f04b62p-2,
    0x1.ed2796p-2, 0x1.ea03fap-2, 0x1.e6e094p-2, 0x1.e3bd6ep-2, 0x1.e09a8cp-2, 0x1.dd77f6p-2,
    0x1.da55b8p-2, 0x1.d733d4p-2, 0x1.d41258p-2, 0x1.d0f146p-2, 0x1.cdd0a8p-2, 0x1.cab088p-2,
    0x1.c790eap-2, 0x1.c471d8p-2, 0x1.c15358p-2, 0x1.be3582p-2, 0x1.bb184p-2, 0x1.b7fba8p-2,
    0x1.b4dfcp-2, 0x1.b1c492p-2, 0x1.aeaa26p-2, 0x1.ab9082p-2, 0x1.a877aep-2, 0x1.a55fb2p-2,
    0x1.a24896p-2, 0x1.9f3262p-2, 0x1.9c1d1cp-2, 0x1.9908ccp-2, 0x1.95f57cp-2, 0x1.92e33p-2,
    0x1.8fd1fp-2, 0x1.8cc1c8p-2, 0x1.89b2bap-2, 0x1.86a4dp-2, 0x1.839812p-2, 0x1.808c88p-2,
    0x1.7d8238p-2, 0x1.7a7928p-2, 0x1.777164p-2, 0x1.746afp-2, 0x1.7165d4p-2, 0x1.6e6218p-2,
    0x1.6b5fc4p-2, 0x1.685eecp-2, 0x1.655f7cp-2, 0x1.62618ap-2, 0x1.5f651cp-2, 0x1.5c6a3cp-2,
    0x1.5970eep-2, 0x1.56793cp-2, 0x1.53832cp-2, 0x1.508ec4p-2, 0x1.4d9c1p-2, 0x1.4aab1p-2,
    0x1.47bbd4p-2, 0x1.44ce5cp-2, 0x1.41e2b2p-2, 0x1.3ef8dep-2, 0x1.3c10e4p-2, 0x1.392adp-2,
    0x1.3646a8p-2, 0x1.33646ep-2, 0x1.30842ep-2, 0x1.2da5fp-2, 0x1.2ac9b6p-2, 0x1.27ef8cp-2,
    0x1.251776p-2, 0x1.22417cp-2, 0x1.1f6da8p-2, 0x1.1c9bfcp-2, 0x1.19cc8p-2, 0x1.16ff4cp-2,
    0x1.143448p-2, 0x1.116b88p-2, 0x1.0ea518p-2, 0x1.0be0f8p-2, 0x1.091f34p-2, 0x1.065fd4p-2,
    0x1.03a2d8p-2, 0x1.00e84cp-2, 0x1.fc606cp-3, 0x1.f6f534p-3, 0x1.f18f08p-3, 0x1.ec2decp-3,
    0x1.e6d1fp-3, 0x1.e17b2p-3, 0x1.dc298cp-3, 0x1.d6dd4p-3, 0x1.d19648p-3, 0x1.cc54bp-3,
    0x1.c7188cp-3, 0x1.c1e1ep-3, 0x1.bcb0bcp-3, 0x1.b7853p-3, 0x1.b25f44p-3, 0x1.ad3f08p-3,
    0x1.a82488p-3, 0x1.a30fdp-3, 0x1.9e0104p-3, 0x1.98f804p-3, 0x1.93f4ecp-3, 0x1.8ef7dp-3,
    0x1.8a00bcp-3, 0x1.850fb8p-3, 0x1.8024d4p-3, 0x1.7b401cp-3, 0x1.766198p-3, 0x1.718958p-3,
    0x1.6cb768p-3, 0x1.67ebdp-3, 0x1.6326a4p-3, 0x1.5e67e4p-3, 0x1.59afa4p-3, 0x1.54fdfp-3,
    0x1.5052dp-3, 0x1.4bae5p-3, 0x1.47107cp-3, 0x1.42796p-3, 0x1.3de908p-3, 0x1.395f8p-3,
    0x1.34dcccp-3, 0x1.3061p-3, 0x1.2bec24p-3, 0x1.277e4p-3, 0x1.231764p-3, 0x1.1eb798p-3,
    0x1.1a5efcp-3, 0x1.160d7p-3, 0x1.11c314p-3, 0x1.0d7ff8p-3, 0x1.09441cp-3, 0x1.050f9p-3,
    0x1.00e264p-3, 0x1.f9793p-4, 0x1.f13c78p-4, 0x1.e90ebp-4, 0x1.e0effp-4, 0x1.d8e05p-4,
    0x1.d0dfd8p-4, 0x1.c8eea8p-4, 0x1.c10cc8p-4, 0x1.b93a58p-4, 0x1.b1776p-4, 0x1.a9c3f8p-4,
    0x1.a2203p-4, 0x1.9a8c2p-4, 0x1.9307d8p-4, 0x1.8b9368p-4, 0x1.842efp-4, 0x1.7cda68p-4,
    0x1.7596p-4, 0x1.6e61bp-4, 0x1.673dap-4, 0x1.6029dp-4, 0x1.592678p-4, 0x1.52337p-4,
    0x1.4b50d8p-4, 0x1.447edp-4, 0x1.3dbd68p-4, 0x1.370cbp-4, 0x1.306cbp-4, 0x1.29dd8p-4,
    0x1.235f28p-4, 0x1.1cf1c8p-4, 0x1.16956p-4, 0x1.104a08p-4, 0x1.0a0fc8p-4, 0x1.03e6cp-4,
    0x1.fb9ddp-5, 0x1.ef90cp-5, 0x1.e3a67p-5, 0x1.d7deep-5, 0x1.cc3a4p-5, 0x1.c0b8bp-5,
    0x1.b55a5p-5, 0x1.aa1f2p-5, 0x1.9f076p-5, 0x1.94131p-5, 0x1.89426p-5, 0x1.7e955p-5,
    0x1.740c2p-5, 0x1.69a6fp-5, 0x1.5f65ap-5, 0x1.55486p-5, 0x1.4b4f5p-5, 0x1.417a8p-5,
    0x1.37ca1p-5, 0x1.2e3e3p-5, 0x1.24d6dp-5, 0x1.1b941p-5, 0x1.12762p-5, 0x1.097dp-5,
    0x1.00a8cp-5, 0x1.eff32p-6, 0x1.dedeep-6, 0x1.ce15p-6, 0x1.bd95ap-6, 0x1.ad60ep-6,
    0x1.9d76ep-6, 0x1.8dd8p-6, 0x1.7e842p-6, 0x1.6f7bap-6, 0x1.60be8p-6, 0x1.524cep-6,
    0x1.4427p-6, 0x1.364dp-6, 0x1.28beep-6, 0x1.1b7cep-6, 0x1.0e872p-6, 0x1.01dep-6,
    0x1.eb02p-7, 0x1.d2e14p-7, 0x1.bb5ap-7, 0x1.a46c8p-7, 0x1.8e18cp-7, 0x1.785fp-7,
    0x1.633f8p-7, 0x1.4eba8p-7, 0x1.3ad04p-7, 0x1.2781p-7, 0x1.14cc8p-7, 0x1.02b38p-7,
    0x1.e26cp-8, 0x1.c0a8p-8, 0x1.a01bp-8, 0x1.80c68p-8, 0x1.62a98p-8, 0x1.45c58p-8,
    0x1.2a1ap-8, 0x1.0fa78p-8, 0x1.ecdcp-9, 0x1.bcdcp-9, 0x1.8f4fp-9, 0x1.6437p-9,
    0x1.3b92p-9, 0x1.1562p-9, 0x1.e35p-10, 0x1.a0c6p-10, 0x1.6326p-10, 0x1.2a72p-10,
    0x1.ed54p-11, 0x1.8f9cp-11, 0x1.3bc4p-11, 0x1.e388p-12, 0x1.634p-12, 0x1.ed7p-13,
    0x1.3bdp-13, 0x1.634p-14, 0x1.3bcp-15, 0x1.3cp-17,
};
int count = 0;

void engine::setup()
{
    apmlitude = 1.f;
    engine::addParam("_Scale", &apmlitude, 0.f, 2.f);
    engine::addParam("_Bands", &band, 0, 2, sbands);
    engine::setMode(ENGINE_MODE_COMPACT);
    ip[0] = N >> 2; // the sizes of the tables above (makewt(), makect() set them)
    ip[1] = N >> 2;
}

void set(float *target, const float *src, float amp, float offset)
{
    for (size_t i = 0; i < FRAME_BUFFER_SIZE; i++)
        target[i] = src[i] * amp + offset;
}

void engine::process()
{
    auto inputL = engine::inputBuffer<0>();
    auto inputR = engine::inputBuffer<1>();
    auto outputL = engine::outputBuffer<0>();
    auto outputR = engine::outputBuffer<1>();
    set(outputL, inputL, apmlitude, 0);
    set(outputR, inputR, apmlitude, 0);

    for (size_t i = 0; i < FRAME_BUFFER_SIZE; i += 2)
    {
        if (_pos == N / 2) // complete: the pair of this step is skipped (it was the step of the FFT)
        {
            _seq[_fill] = ++_done;
            _ready[_fill] = 1;
            _fill = (_fill + 1) % kBlocks;
            if (_fill == _busy)
                _fill = (_fill + 1) % kBlocks;
            _ready[_fill] = 0; // the oldest block, draw() didn't get to it
            _pos = 0;
            continue;
        }
        float h = _window[_pos * 2];
        float h2 = _window[_pos * 2 + 1];
        _blocks[_fill][_pos * 2] = outputL[i] * h / sq_n;
        _blocks[_fill][_pos * 2 + 1] = outputL[i + 1] * h2 / sq_n;
        _pos++;
    }
}

// The spectra of the blocks complete, the oldest first, into magnitudes
static void transform()
{
    for (int i = 0; i < kBlocks; i++)
    {
        int b = -1;
        for (int k = 0; k < kBlocks; k++)
            if (_ready[k] && (b < 0 || _seq[k] < _seq[b]))
                b = k;
        if (b < 0)
            break;
        _busy = b;
        __asm__ volatile("" ::: "memory");
        if (_ready[b]) // process() didn't take it in the meantime
        {
            float *buff = _blocks[b];
            // rdft(N, 1, buff, ip, w) with the tables above
            bitrv2(N, ip + 2, buff);
            cftfsub(N, buff, (float *)_w); // they only read it
            rftfsub(N, buff, N >> 2, (float *)_w + (N >> 2));
            const float xi = buff[0] - buff[1];
            buff[0] += buff[1];
            buff[1] = xi;

            // for some reason, this routine returns the second half of the spectrum (the complex conjugate
            // values of the desired first half), so we need to take the complex conjugates:
            for (int n = 3; n < N; n += 2) // start at n=3 (imaginary part of the first bin after DC)
                buff[n] = -buff[n];

            magnitudes[0] = buff[0];

            for (int k = 1; k < N / 2; k++)
            {
                float re = buff[2 * k];
                float im = buff[2 * k + 1];
                magnitudes[k] += sqrtf(re * re + im * im);
                // auto db =  sqrtf(re * re + im * im);
                // auto db =  20 * log10f(db);
                // auto db = logf(re * re + im * im);
                // magnitudes[k] = db;
            }
            count++;
            __asm__ volatile("" ::: "memory");
            _ready[b] = 0;
        }
        _busy = -1;
    }
}

float fft_read(int s, int e)
{
    float sum = 0;
    while (s <= e)
        sum += magnitudes[s++];

    return (sum / count);
}

float level2[64];
float level[64];

void draw_spectrum(int yy, int hh)
{
    transform();

    float logN2 = logf(N / 2);

    int bands = 16;
    if (band == 1)
        bands = 32;
    else if (band == 2)
        bands = 64;

    const bool fresh = count > 0; // no FFT block since the last draw: keep the levels (fft_read() would be 0/0)
    int to = int(expf(logN2 * 0 / bands));
    for (int b = 0; b < bands; b++)
    {
        int fr = to;
        to = int(expf(logN2 * (b + 1) / bands));

        if (level2[b] > 0)
            level2[b] -= 0.1f;
        else
            level2[b] = 0;

        if (fresh)
            level[b] = 10.f / hh + log10f(fft_read(fr, to));
        level2[b] = std::max(level[b], level2[b]);
    }

    int w = (128 / bands);
    for (size_t i = 0; i < bands; i++)
    {
        auto y = level[i] * hh;
        gfx::fillRect(i * w, yy - y, w - 1, y);

        y = level2[i] * hh;
        gfx::fillRect(i * w, yy - 1 - y, w - 1, 1);
    }

    // uint32_t ylim = 58;
    // for (uint32_t i = 0; i < 128; i++)
    // {
    //     auto y = 40 + -(magnitudes[i] / 2);
    //     gfx::drawLine(i, 58, i, y);
    // };

    if (fresh)
    {
        for (uint32_t i = 0; i < (N / 2); i++)
            magnitudes[i] = 0;
        count = 0;
    }
}

void engine::draw()
{
    draw_spectrum(60, 32);
}
void engine::screensaver()
{
    gfx::clearRect(0, 0, 128, 64);
    draw_spectrum(64, 48);
}
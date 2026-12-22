#include "../../squares-and-circles-api.h"

ENGINE_INSERT_FX(); // offered as INSERT-FX of a track (the I/O page)

#define INLINE __attribute__((always_inline))

#include "fv1/FV1.hpp"
#define FV1 FV1_static
#include "fv1/spn/OEM_1_4.hpp"
#undef FV1

static float raw = 0;
static float pot0, pot1, pot2;

static FV1_static fv1; // its delay memory (64 KB) is allocated: the registers stay in the fast RAM

void engine::setup()
{
    fv1.init(calloc(1, FV1_static::DELAY_BYTES));

    raw = 1.f;
    pot0 = 0.5f;
    pot1 = 0.5f;
    pot2 = 0.5f;

    engine::addParam("D/W", &raw);

    engine::addParam("G-Time", &pot0); // OEM1_4.spn: pot0 = gate time, pot1 = predelay
    engine::addParam("PreD", &pot1);
    engine::addParam("Damp", &pot2);
}

void engine::process()
{
    auto inputL = engine::inputBuffer<0>();
    auto inputR = engine::inputBuffer<1>();
    auto outputL = engine::outputBuffer<0>();
    auto outputR = engine::outputBuffer<1>();

    if (!fv1.ready()) // no RAM: dry
    {
        memcpy(outputL, inputL, sizeof(float) * FRAME_BUFFER_SIZE);
        memcpy(outputR, inputR, sizeof(float) * FRAME_BUFFER_SIZE);
        return;
    }

    fv1.execute<program>(inputL, inputR, pot0, pot1, pot2, outputL, outputR, FRAME_BUFFER_SIZE);

    for (int i = 0; i < FRAME_BUFFER_SIZE; ++i)
    {
        outputL[i] = raw * outputL[i] + (1 - raw) * inputL[i];
        outputR[i] = raw * outputR[i] + (1 - raw) * inputR[i];
    }
}

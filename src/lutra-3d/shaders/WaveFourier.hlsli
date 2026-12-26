#ifndef LUTRA_3D_WAVE_FOURIER_HLSLI
#define LUTRA_3D_WAVE_FOURIER_HLSLI
#include "Brdf.hlsli"
#include "PushConstants.h"
#include <lutra-3d/internal/BufferLayouts.h>

// The sum of many waves at every place in a row or column of a tile. Every group does one of them, with this many threads.
static const uint wave_group_size = wave_tile_resolution / 2;

groupshared WaveTransformValues values[2][wave_tile_resolution];

float2 MultiplyComplex(float2 a, float2 b)
{
    return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

// A fast Fourier transform by Stockham, which goes from values[0] to values[1] and back. Returns which of them has the result.
uint TransformValues(uint thread)
{
    uint source = 0;
    for (uint size = 1; size < wave_tile_resolution; size *= 2)
    {
        GroupMemoryBarrierWithGroupSync();

        const uint place = thread % size;
        const float angle = pi * place / size;
        const float2 turn = float2(cos(angle), sin(angle));
        const WaveTransformValues even = values[source][thread];
        const WaveTransformValues odd = values[source][thread + wave_tile_resolution / 2];
        const float2 turned_offset = MultiplyComplex(turn, odd.sideways_offset);
        const float2 turned_height = MultiplyComplex(turn, odd.height_and_spread);
        const float2 turned_slope = MultiplyComplex(turn, odd.slope);

        WaveTransformValues sum;
        sum.sideways_offset = even.sideways_offset + turned_offset;
        sum.height_and_spread = even.height_and_spread + turned_height;
        sum.slope = even.slope + turned_slope;

        WaveTransformValues difference;
        difference.sideways_offset = even.sideways_offset - turned_offset;
        difference.height_and_spread = even.height_and_spread - turned_height;
        difference.slope = even.slope - turned_slope;

        const uint target = 1 - source;
        const uint first = 2 * (thread - place) + place;
        values[target][first] = sum;
        values[target][first + size] = difference;
        source = target;
    }
    GroupMemoryBarrierWithGroupSync();
    return source;
}

uint GetTransformIndex(uint tile, uint column, uint row)
{
    return (tile * wave_tile_resolution + row) * wave_tile_resolution + column;
}

#endif

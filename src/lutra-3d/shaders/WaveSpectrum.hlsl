#include "WaveFourier.hlsli"
#include <lutra-3d/internal/WaveSpectrum.h>
#include <lutra-gfx/Bindless.hlsli>

// Decides how large every wave is and where its top is at this time, and adds them up along x. WaveTransform.hlsl does the
// rest.

[[vk::push_constant]]
WaveSpectrumConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<WaveSpectrum> spectrum_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<WaveTile> tile_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<WaveTransformValues> transform_buffers[];

// From 0 to 1, as in "Hash Functions for GPU Rendering" by Mark Jarzynski and Marc Olano
float GetRandomShare(uint3 seed)
{
    uint3 bits = seed * 1664525u + 1013904223u;
    bits.x += bits.y * bits.z;
    bits.y += bits.z * bits.x;
    bits.z += bits.x * bits.y;
    bits ^= bits >> 16;
    bits.x += bits.y * bits.z;
    return bits.x * exp2(-32.0);
}

// How much of the waves goes in a direction, for each radian. The angle is that to the wind, which turns short waves more
// easily, so they go in more directions. From "Directional Spectra of Wind-Generated Waves" by Donelan, Hamilton and Hui.
float GetShareOfDirection(float angle, float share_of_large_wave_number)
{
    const float narrowness = clamp(2.4 * pow(share_of_large_wave_number, -0.3), 0.6, 2.4);
    const float hyperbolic_cosine = cosh(narrowness * angle);
    return 0.5 * narrowness / (tanh(narrowness * pi) * hyperbolic_cosine * hyperbolic_cosine);
}

float GetAmplitude(WaveSpectrum spectrum, float2 wave_vector, float distance_between_wave_vectors)
{
    const float wave_number = length(wave_vector);
    const float slope_variance = GetDrawnShare(wave_number) * GetSlopeVariance(spectrum, wave_number);
    const float angle = atan2(
        spectrum.wind_direction.x * wave_vector.y - spectrum.wind_direction.y * wave_vector.x,
        dot(spectrum.wind_direction, wave_vector));
    const float height_variance = slope_variance * GetShareOfDirection(angle, wave_number / spectrum.large_wave_number) / pow(wave_number, 4.0);
    return sqrt(2.0 * height_variance) * distance_between_wave_vectors;
}

// How far a wave has turned from its top at the origin, as a complex number. It takes a whole number of turns until the time
// starts again.
float2 GetPhase(int2 index, uint tile, float wave_number, float time)
{
    const float gravity = 9.81;
    const float surface_tension = 7.4e-5;
    const float angular_speed = sqrt(gravity * wave_number + surface_tension * wave_number * wave_number * wave_number);
    const float turns = round(angular_speed * wave_repeat_time / (2.0 * pi)) * time;
    const float angle = 2.0 * pi * (GetRandomShare(uint3(index + int(wave_tile_resolution), tile)) - frac(turns));
    return float2(cos(angle), sin(angle));
}

// The same as the height of a wave at the origin, half of it for a wave that goes the other way
float2 GetHeight(WaveSpectrum spectrum, WaveTile wave_tile, int2 index, uint tile)
{
    const float distance_between_wave_vectors = 2.0 * pi / wave_tile.size;
    const float2 wave_vector = distance_between_wave_vectors * index;
    const float2 height = GetAmplitude(spectrum, wave_vector, distance_between_wave_vectors) * GetPhase(index, tile, length(wave_vector), spectrum.time);
    const float2 height_of_opposite = GetAmplitude(spectrum, -wave_vector, distance_between_wave_vectors) * GetPhase(-index, tile, length(wave_vector), spectrum.time);
    return 0.5 * (height + float2(height_of_opposite.x, -height_of_opposite.y));
}

WaveTransformValues GetValues(uint2 id, uint tile)
{
    const WaveSpectrum spectrum = spectrum_buffers[constants.wave_spectrum_buffer][0];
    const WaveTile wave_tile = tile_buffers[constants.wave_tile_buffer][tile];

    const int resolution = wave_tile_resolution;
    const int2 index = select(int2(id) < resolution / 2, int2(id), int2(id) - resolution);
    const float2 wave_vector = 2.0 * pi / wave_tile.size * index;
    const float wave_number = length(wave_vector);
    const bool is_in_tile = any(index != 0) && wave_number >= wave_tile.smallest_wave_number && wave_number < wave_tile.largest_wave_number;
    if (!is_in_tile)
    {
        return (WaveTransformValues)0;
    }

    // The water goes around in circles, so it is moved to the sides as far as up and down, a quarter of a turn later. A slope
    // is the wave vector times the height, a quarter of a turn later too.
    const float2 height = GetHeight(spectrum, wave_tile, index, tile);
    const float2 height_a_quarter_later = float2(-height.y, height.x);
    WaveTransformValues result;
    result.sideways_offset = MultiplyComplex(wave_vector / wave_number, height_a_quarter_later);
    result.height_and_spread = MultiplyComplex(float2(1.0, -wave_number), height);
    result.slope = MultiplyComplex(wave_vector, height_a_quarter_later);
    return result;
}

[numthreads(wave_group_size, 1, 1)]
void CS(uint3 group : SV_GroupID, uint thread : SV_GroupThreadID)
{
    const uint row = group.x;
    const uint tile = group.y;
    for (uint first = thread; first < wave_tile_resolution; first += wave_group_size)
    {
        values[0][first] = GetValues(uint2(first, row), tile);
    }

    const uint result = TransformValues(thread);

    for (uint column = thread; column < wave_tile_resolution; column += wave_group_size)
    {
        transform_buffers[constants.transform_buffer][GetTransformIndex(tile, column, row)] = values[result][column];
    }
}

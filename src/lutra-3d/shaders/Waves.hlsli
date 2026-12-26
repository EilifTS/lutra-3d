#ifndef LUTRA_3D_WAVES_HLSLI
#define LUTRA_3D_WAVES_HLSLI
#include "Brdf.hlsli"
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

// Gerstner waves, where the water goes around in circles. That makes the tops sharp and the bottoms wide. The positions are
// where the water would be without waves, along x and z and relative to the camera.

LGX_STORAGE_BUFFERS StructuredBuffer<Wave> wave_buffers[];

// Where the waves move the water to. Those that are too short for vertices this far apart are left out, and the others get
// there gradually.
float3 GetWaveOffset(uint wave_buffer, float sideways_share, float2 position, float distance_between_vertices)
{
    float3 offset = 0.0;
    for (uint i = 0; i < wave_count; i++)
    {
        const Wave wave = wave_buffers[wave_buffer][i];
        const float wave_number = length(wave.wave_vector);
        const float vertices_per_wave = 2.0 * pi / (wave_number * distance_between_vertices);
        const float fewest_vertices = 4.0;
        const float amplitude = wave.amplitude * saturate(vertices_per_wave / fewest_vertices - 1.0);

        float sine;
        float cosine;
        sincos(dot(wave.wave_vector, position) + wave.phase, sine, cosine);
        const float2 sideways = sideways_share * cosine * wave.wave_vector / wave_number;
        offset += amplitude * float3(sideways.x, sine, sideways.y);
    }
    return offset;
}

struct WaveSurface
{
    float3 normal;

    // How much the slope varies within a pixel, as the sum of that along x and z
    float slope_variance;

    // From 1 where some waves are much larger than a pixel to 0 where all of them are smaller
    float visibility;
};

// Only for pixel shaders. Waves that are too short to be seen in the pixel do not change its normal, but make it rougher.
WaveSurface GetWaveSurface(uint wave_buffer, float sideways_share, float2 position)
{
    const float2 position_dx = ddx(position);
    const float2 position_dy = ddy(position);
    float3 normal = float3(0.0, 1.0, 0.0);
    float slope_variance = 0.0;
    float visibility = 0.0;
    for (uint i = 0; i < wave_count; i++)
    {
        const Wave wave = wave_buffers[wave_buffer][i];
        const float2 change_in_a_pixel = float2(dot(wave.wave_vector, position_dx), dot(wave.wave_vector, position_dy));
        const float visible_share = exp(-0.15 * dot(change_in_a_pixel, change_in_a_pixel));

        float sine;
        float cosine;
        sincos(dot(wave.wave_vector, position) + wave.phase, sine, cosine);
        const float2 slope = wave.amplitude * wave.wave_vector;
        const float steepness = length(slope);
        normal -= visible_share * float3(cosine * slope.x, sideways_share * sine * steepness, cosine * slope.y);
        slope_variance += 0.5 * steepness * steepness * (1.0 - visible_share * visible_share);
        visibility = max(visibility, visible_share);
    }

    WaveSurface surface;
    surface.normal = normalize(normal);
    surface.slope_variance = slope_variance;
    surface.visibility = visibility;
    return surface;
}

#endif

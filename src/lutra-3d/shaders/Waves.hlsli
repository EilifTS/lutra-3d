#ifndef LUTRA_3D_WAVES_HLSLI
#define LUTRA_3D_WAVES_HLSLI
#include "PushConstants.h"
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

// Reads the waves that WaveTransform.hlsl added up. The positions are where the water would be without waves, along x and z
// and relative to the camera.

LGX_STORAGE_BUFFERS StructuredBuffer<WaveTile> wave_tile_buffers[];

float2 GetTileCoordinates(WaveTile wave_tile, float2 position)
{
    return position / wave_tile.size + wave_tile.camera_position;
}

// Where the waves move the water to, without those that are too short for vertices this far apart
float3 GetWaveOffset(uint wave_tile_buffer, float sideways_share, float2 position, float distance_between_vertices)
{
    float3 offset = 0.0;
    for (uint i = 0; i < wave_tile_count; i++)
    {
        const WaveTile wave_tile = wave_tile_buffers[wave_tile_buffer][i];
        const float texels_between_vertices = distance_between_vertices * wave_tile_resolution / wave_tile.size;
        const float mip = log2(2.0 * texels_between_vertices);
        offset += lgx::textures_2d[wave_tile.offset_texture].SampleLevel(lgx::samplers[lgx::linear_wrap], GetTileCoordinates(wave_tile, position), mip).xyz;
    }
    return float3(sideways_share, 1.0, sideways_share) * offset;
}

struct WaveSurface
{
    float3 normal;

    // How much the slope varies within a pixel, as the sum of that along x and z
    float slope_variance;
};

// Only for pixel shaders. Waves that are too short to be seen in the pixel do not change its normal, but make it rougher.
WaveSurface GetWaveSurface(uint wave_tile_buffer, float sideways_share, float2 position)
{
    const float2 position_dx = ddx(position);
    const float2 position_dy = ddy(position);
    float2 slope = 0.0;
    float spread = 0.0;
    float slope_variance = 0.0;
    for (uint i = 0; i < wave_tile_count; i++)
    {
        const WaveTile wave_tile = wave_tile_buffers[wave_tile_buffer][i];
        const float4 average = lgx::textures_2d[wave_tile.slope_texture].SampleGrad(
            lgx::samplers[lgx::linear_wrap],
            GetTileCoordinates(wave_tile, position),
            position_dx / wave_tile.size,
            position_dy / wave_tile.size);
        slope += average.xy;
        spread += average.z;
        slope_variance += max(average.w - dot(average.xy, average.xy), 0.0);
    }

    // Where the water is pushed together at the tops of the waves, it is steeper
    const float smallest_width = 0.1;
    WaveSurface surface;
    surface.normal = normalize(float3(-slope.x, max(1.0 + sideways_share * spread, smallest_width), -slope.y));
    surface.slope_variance = slope_variance;
    return surface;
}

#endif

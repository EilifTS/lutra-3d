#include "WaveFourier.hlsli"
#include <lutra-gfx/Bindless.hlsli>

// Adds the waves up along z, after WaveSpectrum.hlsl did it along x

[[vk::push_constant]]
WaveTransformConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<WaveTransformValues> transform_buffers[];
LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> target_images[];

[numthreads(wave_group_size, 1, 1)]
void CS(uint3 group : SV_GroupID, uint thread : SV_GroupThreadID)
{
    const uint column = group.x;
    for (uint first = thread; first < wave_tile_resolution; first += wave_group_size)
    {
        values[0][first] = transform_buffers[constants.transform_buffer][GetTransformIndex(constants.tile, column, first)];
    }

    const uint result = TransformValues(thread);

    for (uint row = thread; row < wave_tile_resolution; row += wave_group_size)
    {
        const WaveTransformValues sum = values[result][row];
        const uint2 texel = uint2(column, row);
        target_images[constants.offset_image][texel] = float4(sum.sideways_offset.x, sum.height_and_spread.x, sum.sideways_offset.y, 0.0);
        target_images[constants.slope_image][texel] = float4(sum.slope, sum.height_and_spread.y, dot(sum.slope, sum.slope));
    }
}

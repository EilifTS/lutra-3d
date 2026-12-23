#ifndef LUTRA_3D_SURFACE_TEXTURES_HLSLI
#define LUTRA_3D_SURFACE_TEXTURES_HLSLI
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

// White without a texture
float4 SampleTexture(uint packed_texture, float2 texture_coordinates)
{
    if (packed_texture == no_texture)
    {
        return 1.0;
    }

    const uint texture_index = packed_texture & 0xFFFF;
    const uint sampler_index = packed_texture >> 16;
    return lgx::textures_2d[NonUniformResourceIndex(texture_index)].Sample(lgx::samplers[NonUniformResourceIndex(sampler_index)], texture_coordinates);
}

#endif

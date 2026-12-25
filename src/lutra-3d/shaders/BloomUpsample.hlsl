#include "PushConstants.h"
#include <lutra-gfx/Bindless.hlsli>

[[vk::push_constant]]
BloomUpsampleConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> target_images[];

// The texels around a place, where those next to it count the most. Without this, the few texels of the small mips could
// be seen.
float3 SampleSmoothly(float2 coordinates, float2 texel_size)
{
    static const float weights[3] = { 0.25, 0.5, 0.25 };
    float3 sum = 0.0;
    for (int y = 0; y < 3; y++)
    {
        for (int x = 0; x < 3; x++)
        {
            const float2 offset = float2(x - 1, y - 1) * texel_size;
            sum += weights[x] * weights[y] * lgx::textures_2d[constants.source_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates + offset, constants.source_mip).rgb;
        }
    }
    return sum;
}

// Replaces a part of the light in a mip with that of the blurrier one after it. There is as much light as before.
[numthreads(bloom_group_size, bloom_group_size, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    uint2 target_size;
    target_images[constants.target_image].GetDimensions(target_size.x, target_size.y);
    if (any(id.xy >= target_size))
    {
        return;
    }

    uint2 source_size;
    uint mip_count;
    lgx::textures_2d[constants.source_texture].GetDimensions(constants.source_mip, source_size.x, source_size.y, mip_count);
    const float3 blurrier_light = SampleSmoothly((id.xy + 0.5) / target_size, 1.0 / source_size);

    const float3 light = target_images[constants.target_image][id.xy].rgb;
    target_images[constants.target_image][id.xy] = float4(lerp(light, blurrier_light, constants.blurrier_share), 1.0);
}

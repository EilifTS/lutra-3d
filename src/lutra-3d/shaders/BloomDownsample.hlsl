#include "FiniteLight.hlsli"
#include "PushConstants.h"
#include <lutra-gfx/Bindless.hlsli>

[[vk::push_constant]]
BloomDownsampleConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> target_images[];

float3 LoadLight(float2 coordinates)
{
    const Texture2D source = lgx::textures_2d[constants.source_texture];
    const float3 light = source.SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates, constants.source_mip).rgb;
    if (any(isnan(light)))
    {
        // The sampler can not blend infinite light with that next to it
        return MakeFinite(source.SampleLevel(lgx::samplers[lgx::point_clamp], coordinates, constants.source_mip).rgb);
    }
    return MakeFinite(light);
}

// A pixel that is much brighter than those around it is often only there in some images, and its bloom would flicker. So
// bright groups of pixels count less in the first mip.
float GetWeight(float3 light)
{
    if (constants.is_first == 0)
    {
        return 1.0;
    }
    return 1.0 / (1.0 + constants.exposure * max(light.r, max(light.g, light.b)));
}

// The weighted average of 13 samples between the pixels, in five squares that overlap. Fewer of them would make small
// lights jump when they move. This is from "Next Generation Post Processing in Call of Duty: Advanced Warfare" by Jorge
// Jimenez.
float3 Downsample(float2 coordinates, float2 texel_size)
{
    float3 outer[3][3];
    for (int y = 0; y < 3; y++)
    {
        for (int x = 0; x < 3; x++)
        {
            outer[y][x] = LoadLight(coordinates + 2.0 * float2(x - 1, y - 1) * texel_size);
        }
    }

    float3 middle = 0.0;
    for (int row = 0; row < 2; row++)
    {
        for (int column = 0; column < 2; column++)
        {
            middle += 0.25 * LoadLight(coordinates + (2.0 * float2(column, row) - 1.0) * texel_size);
        }
    }

    const float middle_share = 0.5;
    const float corner_share = 0.125;
    float sum_of_weights = middle_share * GetWeight(middle);
    float3 sum = sum_of_weights * middle;
    for (int top = 0; top < 2; top++)
    {
        for (int left = 0; left < 2; left++)
        {
            const float3 corner = 0.25 * (outer[top][left] + outer[top][left + 1] + outer[top + 1][left] + outer[top + 1][left + 1]);
            const float weight = corner_share * GetWeight(corner);
            sum += weight * corner;
            sum_of_weights += weight;
        }
    }
    return sum / sum_of_weights;
}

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
    target_images[constants.target_image][id.xy] = float4(Downsample((id.xy + 0.5) / target_size, 1.0 / source_size), 1.0);
}

#include "FiniteLight.hlsli"
#include "PushConstants.h"
#include <lutra-gfx/Bindless.hlsli>

// Copies an image, and makes each mip of the copy from the one before it

[[vk::push_constant]]
BlurredLightConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> target_images[];

[numthreads(blurred_light_group_size, blurred_light_group_size, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    uint2 target_size;
    target_images[constants.target_image].GetDimensions(target_size.x, target_size.y);
    if (any(id.xy >= target_size))
    {
        return;
    }

    const Texture2D source = lgx::textures_2d[constants.source_texture];
    if (constants.is_first != 0)
    {
        target_images[constants.target_image][id.xy] = float4(MakeFinite(source.Load(int3(id.xy, 0)).rgb), 1.0);
        return;
    }

    // Each sample is the average of four texels. Those of neighbors overlap, which makes the mips smooth.
    uint2 source_size;
    uint mip_count;
    source.GetDimensions(constants.source_mip, source_size.x, source_size.y, mip_count);
    float3 sum = 0.0;
    for (int y = -1; y <= 1; y += 2)
    {
        for (int x = -1; x <= 1; x += 2)
        {
            const float2 position = (id.xy + 0.5) / target_size + float2(x, y) / source_size;
            sum += source.SampleLevel(lgx::samplers[lgx::linear_clamp], position, constants.source_mip).rgb;
        }
    }
    target_images[constants.target_image][id.xy] = float4(0.25 * sum, 1.0);
}

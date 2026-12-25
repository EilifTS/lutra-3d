#include "Environment.hlsli"
#include "PushConstants.h"

[[vk::push_constant]]
EnvironmentDiffuseConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> diffuse_images[];

// Matte surfaces average the light so much that directions as far apart as this are enough
static const uint row_count = 64;
static const uint column_count = 2 * row_count;

// The average light on matte surfaces that face every direction
[numthreads(environment_group_size, environment_group_size, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    const float3 normal = GetEnvironmentDirection(id.xy, diffuse_environment_size);

    // Rounded up so that nothing between the directions is left out
    const float mip = ceil(GetPanoramaMip(constants.panorama_texture, pi / row_count));

    float3 sum = 0.0;
    float sum_of_shares = 0.0;
    for (uint row = 0; row < row_count; row++)
    {
        for (uint column = 0; column < column_count; column++)
        {
            // The rows at the top and bottom go around a smaller part of the sphere
            const float2 coordinates = (float2(column, row) + 0.5) / float2(column_count, row_count);
            const float3 to_light = GetPanoramaDirection(coordinates);
            const float share = sin(pi * coordinates.y) * max(dot(normal, to_light), 0.0);

            sum += share * SamplePanorama(constants.panorama_texture, to_light, mip);
            sum_of_shares += share;
        }
    }
    diffuse_images[constants.diffuse_image][id.xy] = float4(sum / sum_of_shares, 1.0);
}

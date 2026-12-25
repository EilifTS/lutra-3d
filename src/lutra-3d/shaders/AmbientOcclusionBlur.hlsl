#include "FullscreenTriangle.hlsli"
#include "PushConstants.h"
#include "RelativePosition.hlsli"

// Averages the pixels around each one that are on the same surface

[[vk::push_constant]]
AmbientOcclusionBlurConstants constants;

float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const Texture2D occlusion = lgx::textures_2d[constants.occlusion_texture];
    const int2 pixel = int2(input.position.xy);
    float2 image_size;
    occlusion.GetDimensions(image_size.x, image_size.y);

    float3 position;
    if (!LoadRelativePosition(constants.textures, lighting, pixel, image_size, position))
    {
        return 1.0;
    }
    const float3 normal = LoadSurface(constants.textures, input.position).normal;
    const float largest_distance_from_surface = 0.1 * constants.distance;

    float2 sum = 0.0;
    float sum_of_weights = 0.0;
    for (int y = -2; y <= 2; y++)
    {
        for (int x = -2; x <= 2; x++)
        {
            const int2 neighbor = pixel + int2(x, y);
            float3 neighbor_position;
            if (any(neighbor < 0) || any(neighbor >= int2(image_size)) || !LoadRelativePosition(constants.textures, lighting, neighbor, image_size, neighbor_position))
            {
                continue;
            }

            // The directions repeat every four pixels, so the first and last of five count as one together
            const float pattern_weight = (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
            const float surface_weight = saturate(1.0 - abs(dot(normal, neighbor_position - position)) / largest_distance_from_surface);
            const float weight = pattern_weight * surface_weight;
            sum += weight * occlusion.Load(int3(neighbor, 0)).rg;
            sum_of_weights += weight;
        }
    }
    return float4(sum / sum_of_weights, 0.0, 1.0);
}

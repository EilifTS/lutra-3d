#include "FullscreenTriangle.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"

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

    const float depth = LoadDepth(constants.textures, input.position);
    if (depth == 0.0)
    {
        return 1.0;
    }

    // Only the distance of each neighbor from the surface matters, as a share of the largest one that counts. Along the image
    // that is linear before the division by the depth, so there is no need for the position of every neighbor.
    const float3 normal = LoadSurface(constants.textures, input.position).normal;
    const float largest_distance_from_surface = 0.1 * constants.distance;
    const float3 scaled_normal = normal * (lighting.near_plane / largest_distance_from_surface);
    const float along_normal = dot(scaled_normal, GetRay(lighting, 2.0 * input.position.xy / image_size - 1.0));
    const float change_to_right = 2.0 / image_size.x * dot(scaled_normal, lighting.ray_right);
    const float change_down = 2.0 / image_size.y * dot(scaled_normal, lighting.ray_down);

    float2 sum = 0.0;
    float sum_of_weights = 0.0;
    for (int y = -2; y <= 2; y++)
    {
        for (int x = -2; x <= 2; x++)
        {
            const int2 neighbor = pixel + int2(x, y);
            if (any(neighbor < 0) || any(neighbor >= int2(image_size)))
            {
                continue;
            }

            const float neighbor_depth = LoadDepth(constants.textures, float4(neighbor, 0.0, 1.0));
            if (neighbor_depth == 0.0)
            {
                continue;
            }

            // The directions repeat every four pixels, so the first and last of five count as one together
            const float pattern_weight = (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
            const float neighbor_along_normal = along_normal + x * change_to_right + y * change_down;
            const float surface_weight = saturate(1.0 - abs(neighbor_along_normal / neighbor_depth - along_normal / depth));
            const float weight = pattern_weight * surface_weight;
            sum += weight * occlusion.Load(int3(neighbor, 0)).rg;
            sum_of_weights += weight;
        }
    }
    return float4(sum / sum_of_weights, 0.0, 1.0);
}

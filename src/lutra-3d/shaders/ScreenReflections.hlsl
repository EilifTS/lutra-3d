#include "FiniteLight.hlsli"
#include "FullscreenTriangle.hlsli"
#include "HiddenSkylight.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"
#include "ScreenReflection.hlsli"

// Replaces the reflected skylight with what else the image shows in the direction that it comes from

[[vk::push_constant]]
ScreenReflectionsConstants constants;

// One of the directions around the main one, which are different in neighboring pixels and in each image
float3 GetSpreadDirection(float3 main_direction, float3 normal, float deviation, uint2 pixel)
{
    // Without the few that are the furthest away, which would be seen as noise
    const float share_of_directions = 0.95;
    const float distance = deviation * sqrt(-2.0 * log(1.0 - share_of_directions * GetPattern(pixel, constants.pattern_shift[0])));
    const float angle = 2.0 * pi * GetPattern(pixel.yx + uint2(1, 2), constants.pattern_shift[1]);

    const float3 axis = abs(main_direction.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 right = normalize(cross(main_direction, axis));
    const float3 up = cross(right, main_direction);
    const float3 direction = normalize(main_direction + distance * (cos(angle) * right + sin(angle) * up));

    // Away from the surface if it went into it
    return direction - 2.0 * min(dot(direction, normal), 0.0) * normal;
}

// Added to what is already in the target, which can make it darker
float4 PS(FullscreenVertex input) : SV_Target0
{
    const float depth = LoadDepth(constants.textures, input.position);
    const Surface surface = LoadSurface(constants.textures, input.position);
    const bool is_sky = depth == 0.0;
    if (is_sky || surface.roughness >= roughness_without_reflections)
    {
        return 0.0;
    }

    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const View view = view_buffers[constants.view_buffer][camera_view];
    const float3 ray = GetRay(lighting, input.screen_position);
    const float3 to_viewer = -normalize(ray);
    const float3 relative_position = ray * (lighting.near_plane / depth);

    ReflectedImage image;
    image.light_texture = constants.blurred_light_texture;
    image.depth_texture = constants.textures.depth;
    image.normal_texture = constants.textures.normal_roughness_occlusion;
    image.distance = constants.distance;
    image.lowest_height = constants.lowest_height;

    // Blurring what is reflected leaves its outline sharp, so with temporal antialiasing half of the blur comes from that
    const float3 main_direction = GetMainReflection(surface, to_viewer);
    const float step_offset = GetPattern(uint2(input.position.xy), constants.pattern_shift[0]);
    const float deviation = (constants.has_history != 0 ? sqrt(0.5) : 1.0) * GetReflectionDeviation(surface.roughness);
    const float3 direction = constants.has_history != 0 ? GetSpreadDirection(main_direction, surface.normal, deviation, uint2(input.position.xy)) : main_direction;
    const Reflection reflection = FindReflection(view, lighting, image, surface, relative_position, direction, deviation, step_offset);
    if (reflection.share == 0.0)
    {
        return 0.0;
    }

    const Skylight skylight = GetVisibleSkylight(constants.occlusion_texture, lighting, surface, relative_position, to_viewer, input.position);
    const float3 change = reflection.share * (reflection.light - skylight.reflected);
    return float4(GetSpecularShares(surface, to_viewer).single_bounce * change, 0.0);
}

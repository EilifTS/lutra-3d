#ifndef LUTRA_3D_SUN_SHADOW_HLSLI
#define LUTRA_3D_SUN_SHADOW_HLSLI
#include "LightingParameters.hlsli"
#include "Scene.hlsli"
#include "ShadowMapFilter.hlsli"

float3 GetPositionInCascade(uint view_buffer, uint cascade, float3 relative_position)
{
    const float4x4 clip_from_relative = view_buffers[view_buffer][first_cascade_view + cascade].clip_from_relative;
    return mul(clip_from_relative, float4(relative_position, 1.0)).xyz;
}

float SampleCascade(uint view_buffer, LightingParameters lighting, uint cascade, float3 relative_position, float3 normal)
{
    const float offset = GetShadowOffset(lighting.shadow_texel_sizes[cascade], normal, lighting.direction_to_sun);
    const float3 position = GetPositionInCascade(view_buffer, cascade, relative_position + offset * normal);
    return SampleShadowMap(lighting.shadow_maps[cascade], shadow_map_size, float3(0.5 + 0.5 * position.xy, position.z));
}

// How much of the sunlight reaches a position
float GetSunVisibility(uint view_buffer, LightingParameters lighting, float3 relative_position, float3 normal)
{
    const float distance = length(relative_position);
    if (distance >= lighting.shadow_distance)
    {
        return 1.0;
    }

    // One at the edges of what each cascade covers
    float4 distances_from_center;
    for (uint i = 0; i < cascade_count; i++)
    {
        const float3 position = GetPositionInCascade(view_buffer, i, relative_position);
        distances_from_center[i] = max(max(abs(position.x), abs(position.y)), abs(2.0 * position.z - 1.0));
    }

    // The sharpest one that the position is inside of. Each is inside of the next, and everything that can be seen is inside
    // of the last.
    const float inside_of_border = 1.0 - 2.0 * shadow_map_border / shadow_map_size;
    const uint last_cascade = cascade_count - 1;
    const uint too_small_cascades = dot(select(distances_from_center >= inside_of_border, 1.0, 0.0), 1.0);
    const uint cascade = min(too_small_cascades, last_cascade);

    // The change to the next cascade is gradual, so that it is not seen as a line. So is the end of the shadows.
    const float share_of_fade = 0.1;
    float visibility = SampleCascade(view_buffer, lighting, cascade, relative_position, normal);
    const float change_of_cascade = saturate((distances_from_center[cascade] - (inside_of_border - share_of_fade)) / share_of_fade);
    if (change_of_cascade > 0.0 && cascade < last_cascade)
    {
        const float visibility_in_next = SampleCascade(view_buffer, lighting, cascade + 1, relative_position, normal);
        visibility = lerp(visibility, visibility_in_next, change_of_cascade);
    }

    const float end_of_shadows = saturate((distance / lighting.shadow_distance - (1.0 - share_of_fade)) / share_of_fade);
    return lerp(visibility, 1.0, end_of_shadows);
}

#endif

#ifndef LUTRA_3D_SUN_SHADOW_HLSLI
#define LUTRA_3D_SUN_SHADOW_HLSLI
#include "LightingParameters.hlsli"

static const uint texels_blurred_to_each_side = 3;

// Leaves room for the blur and the offset from the surface at the edges of a shadow map
static const uint border_texel_count = 8;

// How much of the light gets through to a position, averaged over 5x5 texels where those in the middle count the most. The
// average changes smoothly between texels, which takes a sixth row and column.
float SampleShadowMap(uint shadow_map, float3 position)
{
    const float2 texel_position = position.xy * shadow_map_size;
    const float2 middle_corner = floor(texel_position + 0.5);
    const float2 within_texel = texel_position + 0.5 - middle_corner;
    const float2 weights[6] = { 1.0 - within_texel, 3.0 - 2.0 * within_texel, 4.0 - within_texel, 3.0 + within_texel, 1.0 + 2.0 * within_texel, within_texel };
    const float sum_of_weights = 144.0;

    float lit = 0.0;
    for (uint row = 0; row < 6; row += 2)
    {
        for (uint column = 0; column < 6; column += 2)
        {
            // Between the four texels of these rows and columns, which are in the order that a gather gives
            const float2 corner = middle_corner + float2(column, row) - 2.0;
            const float4 depths = lgx::textures_2d[NonUniformResourceIndex(shadow_map)].GatherRed(lgx::samplers[lgx::point_clamp], corner / shadow_map_size);
            const float4 column_weights = float4(weights[column].x, weights[column + 1].x, weights[column + 1].x, weights[column].x);
            const float4 row_weights = float4(weights[row + 1].y, weights[row + 1].y, weights[row].y, weights[row].y);
            const float4 is_lit = select(position.z >= depths, 1.0, 0.0);
            lit += dot(is_lit, column_weights * row_weights);
        }
    }
    return lit / sum_of_weights;
}

float3 GetPositionInCascade(uint view_buffer, uint cascade, float3 relative_position)
{
    const float4x4 clip_from_relative = view_buffers[view_buffer][first_cascade_view + cascade].clip_from_relative;
    return mul(clip_from_relative, float4(relative_position, 1.0)).xyz;
}

float SampleCascade(uint view_buffer, LightingParameters lighting, uint cascade, float3 relative_position, float3 normal)
{
    // Without this a surface would cast shadows on itself, since a texel has one depth for all of its area. The steeper the
    // light, the more the depth of the surface changes within the blur.
    const float n_dot_l = dot(normal, lighting.direction_to_sun);
    const float sin_angle = sqrt(saturate(1.0 - n_dot_l * n_dot_l));
    const float offset = lighting.shadow_texel_sizes[cascade] * (0.5 + texels_blurred_to_each_side * sin_angle);

    const float3 position = GetPositionInCascade(view_buffer, cascade, relative_position + offset * normal);
    return SampleShadowMap(lighting.shadow_maps[cascade], float3(0.5 + 0.5 * position.xy, position.z));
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
    const float inside_of_border = 1.0 - 2.0 * border_texel_count / shadow_map_size;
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

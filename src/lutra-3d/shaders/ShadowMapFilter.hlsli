#ifndef LUTRA_3D_SHADOW_MAP_FILTER_HLSLI
#define LUTRA_3D_SHADOW_MAP_FILTER_HLSLI
#include <lutra-gfx/Bindless.hlsli>

static const uint texels_blurred_to_each_side = 3;

// How much of the light gets through to a position in a shadow map, which goes from 0 to 1. It is averaged over 5x5 texels where those in the middle count the most. The
// average changes smoothly between texels, which takes a sixth row and column.
float SampleShadowMap(uint shadow_map, uint size, float3 position)
{
    const float2 texel_position = position.xy * size;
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
            const float4 depths = lgx::textures_2d[NonUniformResourceIndex(shadow_map)].GatherRed(lgx::samplers[lgx::point_clamp], corner / size);
            const float4 column_weights = float4(weights[column].x, weights[column + 1].x, weights[column + 1].x, weights[column].x);
            const float4 row_weights = float4(weights[row + 1].y, weights[row + 1].y, weights[row].y, weights[row].y);
            const float4 is_lit = select(position.z >= depths, 1.0, 0.0);
            lit += dot(is_lit, column_weights * row_weights);
        }
    }
    return lit / sum_of_weights;
}

// How far to move a position along its normal before looking it up. Without this a surface would cast shadows on itself,
// since a texel has one depth for all of its area. The steeper the light, the more the depth of the surface changes within
// the blur. The direction is that which the depth is measured along.
float GetShadowOffset(float texel_size, float3 normal, float3 direction_of_depth)
{
    const float cosine = dot(normal, direction_of_depth);
    const float sine = sqrt(saturate(1.0 - cosine * cosine));
    return texel_size * (0.5 + texels_blurred_to_each_side * sine);
}

#endif

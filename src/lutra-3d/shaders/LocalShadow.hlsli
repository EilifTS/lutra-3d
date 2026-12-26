#ifndef LUTRA_3D_LOCAL_SHADOW_HLSLI
#define LUTRA_3D_LOCAL_SHADOW_HLSLI
#include "LightingParameters.hlsli"
#include "Scene.hlsli"
#include "ShadowMapFilter.hlsli"

// The side of a cube that a direction from its middle goes through, in the order of LocalShadows.cpp
uint GetCubeSide(float3 direction)
{
    const float3 lengths = abs(direction);
    const uint axis = lengths.x >= max(lengths.y, lengths.z) ? 0 : (lengths.y >= lengths.z ? 1 : 2);
    return 2 * axis + (direction[axis] < 0.0 ? 1 : 0);
}

// How much of the light from a point light or spot light reaches a position in its range and cone
float GetLocalLightVisibility(LightingParameters lighting, LocalLight light, uint light_index, float3 position_from_light, float3 normal)
{
    if (light.shadow_view_count == 0)
    {
        return 1.0;
    }

    const bool is_cube = light.shadow_view_count == cube_side_count;
    const uint side = is_cube ? GetCubeSide(position_from_light) : 0;
    const uint size = is_cube ? cube_shadow_map_size : cone_shadow_map_size;
    const View view = view_buffers[lighting.light_view_buffer][light_index * cube_side_count + side];

    const float3 forward = view.clip_from_relative[3].xyz;
    const float reach = 1.0 / length(view.clip_from_relative[0].xyz);
    const float texel_size = 2.0 * reach * dot(forward, position_from_light) / size;
    const float3 moved_position = position_from_light + GetShadowOffset(texel_size, normal, forward) * normal;

    const float4 position = mul(view.clip_from_relative, float4(moved_position, 1.0));
    return SampleShadowMap(view.shadow_map, size, float3(0.5 + 0.5 * position.xy / position.w, position.z / position.w));
}

#endif

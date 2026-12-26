#include "FiniteLight.hlsli"
#include "Fog.hlsli"
#include "FullscreenTriangle.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"

// Draws the fog in front of everything that is not transparent, including the sky and the water

[[vk::push_constant]]
FogConstants constants;

// The alpha is the share of the light in the target that is lost
float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float3 ray = GetRay(lighting, input.screen_position);
    const float3 direction = normalize(ray);
    const float depth = LoadDepth(constants.textures, input.position);
    const bool is_sky = depth == 0.0;
    const float distance = is_sky ? distance_to_sky : length(ray) * (lighting.near_plane / depth);

    const float lost_share = 1.0 - GetFogTransmittance(lighting.fog, 0.0, direction, distance);
    return float4(MakeFinite(lost_share * GetFogLight(lighting, direction)), lost_share);
}

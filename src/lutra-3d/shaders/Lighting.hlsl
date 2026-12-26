#include "FiniteLight.hlsli"
#include "FullscreenTriangle.hlsli"
#include "HiddenSkylight.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"
#include "SurfaceLighting.hlsli"

[[vk::push_constant]]
LightingConstants constants;

// Added to what is already in the target, which is the light that the surfaces give off, if the alpha is 0. Otherwise it
// replaces that.
float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float3 ray = GetRay(lighting, input.screen_position);
    const float3 to_viewer = -normalize(ray);
    const float pixel_angle = max(length(ddx(to_viewer)), length(ddy(to_viewer)));
    const float depth = LoadDepth(constants.textures, input.position);
    const bool is_sky = depth == 0.0;
    if (is_sky)
    {
        return float4(GetSkyColor(lighting, -to_viewer, pixel_angle), 1.0);
    }

    const Surface surface = LoadSurface(constants.textures, input.position);
    const float3 relative_position = ray * (lighting.near_plane / depth);
    const float3 sunlight = ReflectSun(constants.view_buffer, lighting, surface, relative_position, to_viewer);
    const Skylight skylight = GetVisibleSkylight(constants.occlusion_texture, lighting, surface, relative_position, to_viewer, input.position);
    return float4(MakeFinite(sunlight + ReflectSurroundings(surface, to_viewer, skylight.reflected, skylight.diffuse)), 0.0);
}

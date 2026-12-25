#include "FullscreenTriangle.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"
#include "Sky.hlsli"
#include "SunShadow.hlsli"

[[vk::push_constant]]
LightingConstants constants;

float3 ReflectSun(LightingParameters lighting, Surface surface, float3 relative_position, float3 to_viewer)
{
    const float3 without_shadow = ReflectDirectionalLight(surface, to_viewer, lighting.direction_to_sun, lighting.sun_illuminance);
    if (all(without_shadow == 0.0))
    {
        return 0.0;
    }
    return without_shadow * GetSunVisibility(constants.view_buffer, lighting, relative_position, surface.normal);
}

float3 ReflectSky(LightingParameters lighting, Surface surface, float3 to_viewer)
{
    const float3 main_direction = GetMainReflection(surface, to_viewer);
    const float3 reflected_light = GetBlurredSky(lighting.sky, lighting.sky_weights_texture, main_direction, surface.roughness);
    const float3 diffuse_light = GetDiffuseSkylight(lighting.sky, lighting.sky_weights_texture, surface.normal);
    return ReflectSurroundings(surface, to_viewer, reflected_light, diffuse_light);
}

// Textures and what is around a pixel often show the same creases, which would be too dark with both of them
float GetSkyVisibility(Surface surface, float4 pixel_position)
{
    if (constants.occlusion_texture == no_texture)
    {
        return surface.occlusion;
    }
    return min(surface.occlusion, lgx::textures_2d[constants.occlusion_texture].Load(int3(pixel_position.xy, 0)).r);
}

// Added to what is already in the target, which is the light that the surfaces give off, if the alpha is 0. Otherwise it
// replaces that.
float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float3 ray = GetRay(lighting, input.screen_position);
    const float depth = LoadDepth(constants.textures, input.position);
    const bool is_sky = depth == 0.0;
    if (is_sky)
    {
        return float4(GetSkyColor(lighting.sky, normalize(ray)), 1.0);
    }

    const Surface surface = LoadSurface(constants.textures, input.position);
    const float3 relative_position = ray * (lighting.near_plane / depth);
    const float3 to_viewer = -normalize(ray);
    const float3 sunlight = ReflectSun(lighting, surface, relative_position, to_viewer);
    const float3 skylight = ReflectSky(lighting, surface, to_viewer);
    return float4(sunlight + GetSkyVisibility(surface, input.position) * skylight, 0.0);
}

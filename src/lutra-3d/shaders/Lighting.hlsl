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

// The share of the light that reaches a surface when some of it comes from what is around it, which then is taken to have the
// same color. This is from "Practical Realtime Strategies for Accurate Indirect Occlusion" by Jimenez et al.
float3 AddBouncedLight(float visibility, float3 color)
{
    const float3 a = 2.0404 * color - 0.3324;
    const float3 b = -4.7951 * color + 0.6417;
    const float3 c = 2.7552 * color + 0.6903;
    return clamp(((a * visibility + b) * visibility + c) * visibility, visibility, 1.0);
}

float3 ReflectSky(LightingParameters lighting, Surface surface, float3 to_viewer, float4 pixel_position)
{
    const float3 main_direction = GetMainReflection(surface, to_viewer);
    const float3 reflected_light = GetBlurredSky(lighting, main_direction, surface.roughness);
    const float3 diffuse_light = GetDiffuseSkylight(lighting, surface.normal);
    if (constants.occlusion_texture == no_texture)
    {
        return surface.occlusion * ReflectSurroundings(surface, to_viewer, reflected_light, diffuse_light);
    }

    // What hides the sky is seen in the reflection instead, and is lit about as much as this surface
    const float2 visibility = lgx::textures_2d[constants.occlusion_texture].Load(int3(pixel_position.xy, 0)).rg;
    const float3 visible_diffuse_light = AddBouncedLight(visibility.x, surface.base_color) * diffuse_light;
    const float3 light_from_nearby = surface.base_color * visible_diffuse_light;
    const float3 visible_reflected_light = lerp(light_from_nearby, reflected_light, visibility.y);

    // Textures and what is around a pixel often show the same creases, which would be too dark with both of them
    const float3 darker_reflected_light = min(surface.occlusion * reflected_light, visible_reflected_light);
    const float3 darker_diffuse_light = min(surface.occlusion * diffuse_light, visible_diffuse_light);
    return ReflectSurroundings(surface, to_viewer, darker_reflected_light, darker_diffuse_light);
}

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
    const float3 sunlight = ReflectSun(lighting, surface, relative_position, to_viewer);
    const float3 skylight = ReflectSky(lighting, surface, to_viewer, input.position);
    return float4(sunlight + skylight, 0.0);
}

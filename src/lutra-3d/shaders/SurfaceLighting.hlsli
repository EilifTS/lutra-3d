#ifndef LUTRA_3D_SURFACE_LIGHTING_HLSLI
#define LUTRA_3D_SURFACE_LIGHTING_HLSLI
#include "Brdf.hlsli"
#include "Sky.hlsli"
#include "SunShadow.hlsli"

// The light that a surface reflects to the viewer from each source. Positions are relative to the camera.

float3 ReflectSun(uint view_buffer, LightingParameters lighting, Surface surface, float3 relative_position, float3 to_viewer)
{
    const float3 without_shadow = ReflectDirectionalLight(surface, to_viewer, lighting.direction_to_sun, lighting.sun_illuminance);
    if (all(without_shadow == 0.0))
    {
        return 0.0;
    }
    return without_shadow * GetSunVisibility(view_buffer, lighting, relative_position, surface.normal);
}

struct Skylight
{
    float3 reflected;
    float3 diffuse;
};

// From a sky that nothing hides
Skylight GetSkylight(LightingParameters lighting, Surface surface, float3 to_viewer)
{
    Skylight skylight;
    skylight.reflected = GetBlurredSky(lighting, GetMainReflection(surface, to_viewer), surface.roughness);
    skylight.diffuse = GetDiffuseSkylight(lighting, surface.normal);
    return skylight;
}

// How much light reaches a surface that faces the light
float3 GetIlluminance(LocalLight light, float distance, float3 direction_from_light)
{
    const float share_of_range = distance / light.range;
    const float fade_at_range = saturate(1.0 - pow(share_of_range, 4.0));
    const float cone = saturate(dot(direction_from_light, light.direction) * light.cone_scale + light.cone_offset);
    return light.intensity * (fade_at_range * fade_at_range * cone * cone / (distance * distance));
}

// Zero outside of what the light can reach
float3 GetLocalLight(LocalLight light, float3 position_from_light, out float3 direction_from_light)
{
    // Keeps the light from getting infinitely bright
    const float smallest_distance = 0.01;
    const float distance = max(length(position_from_light), smallest_distance);
    direction_from_light = position_from_light / distance;
    if (distance >= light.range)
    {
        return 0.0;
    }
    return GetIlluminance(light, distance, direction_from_light);
}

#endif

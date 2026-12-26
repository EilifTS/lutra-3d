#ifndef LUTRA_3D_SURFACE_LIGHTING_HLSLI
#define LUTRA_3D_SURFACE_LIGHTING_HLSLI
#include "Brdf.hlsli"
#include "Fog.hlsli"
#include "LocalShadow.hlsli"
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
Skylight GetSkylight(LightingParameters lighting, Surface surface, float3 relative_position, float3 to_viewer)
{
    Skylight skylight;
    skylight.reflected = GetBlurredSkyInFog(lighting, relative_position, GetMainReflection(surface, to_viewer), surface.roughness);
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

// From every light in the scene, for what is drawn after the lights
float3 ReflectLocalLights(LightingParameters lighting, uint light_buffer, uint light_count, Surface surface, float3 camera_position, float3 relative_position, float3 to_viewer)
{
    float3 reflected = 0.0;
    for (uint i = 0; i < light_count; i++)
    {
        const LocalLight light = light_buffers[light_buffer][i];
        float3 direction_from_light;
        const float3 position_from_light = relative_position - (light.position - camera_position);
        const float3 illuminance = GetLocalLight(light, position_from_light, direction_from_light);
        if (any(illuminance > 0.0))
        {
            const float visibility = GetLocalLightVisibility(lighting, light, i, position_from_light, surface.normal);
            reflected += visibility * ReflectDirectionalLight(surface, to_viewer, -direction_from_light, illuminance);
        }
    }
    return reflected;
}

#endif

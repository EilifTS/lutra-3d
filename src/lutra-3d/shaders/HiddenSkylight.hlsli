#ifndef LUTRA_3D_HIDDEN_SKYLIGHT_HLSLI
#define LUTRA_3D_HIDDEN_SKYLIGHT_HLSLI
#include "SurfaceLighting.hlsli"

// The share of the light that reaches a surface when some of it comes from what is around it, which then is taken to have the
// same color. This is from "Practical Realtime Strategies for Accurate Indirect Occlusion" by Jimenez et al.
float3 AddBouncedLight(float visibility, float3 color)
{
    const float3 a = 2.0404 * color - 0.3324;
    const float3 b = -4.7951 * color + 0.6417;
    const float3 c = 2.7552 * color + 0.6903;
    return clamp(((a * visibility + b) * visibility + c) * visibility, visibility, 1.0);
}

// What is left of the skylight past what hides the sky, with the light that comes from there instead. The occlusion texture
// is no_texture if only the material hides something.
Skylight GetVisibleSkylight(uint occlusion_texture, LightingParameters lighting, Surface surface, float3 relative_position, float3 to_viewer, float4 pixel_position)
{
    const Skylight skylight = GetSkylight(lighting, surface, relative_position, to_viewer);
    Skylight visible;
    visible.reflected = surface.occlusion * skylight.reflected;
    visible.diffuse = surface.occlusion * skylight.diffuse;
    if (occlusion_texture == no_texture)
    {
        return visible;
    }

    // What hides the sky is seen in the reflection instead, and is lit about as much as this surface
    const float2 visibility = lgx::textures_2d[occlusion_texture].Load(int3(pixel_position.xy, 0)).rg;
    const float3 diffuse = AddBouncedLight(visibility.x, surface.base_color) * skylight.diffuse;
    const float3 light_from_nearby = surface.base_color * diffuse;
    const float3 reflected = lerp(light_from_nearby, skylight.reflected, visibility.y);

    // Textures and what is around a pixel often show the same creases, which would be too dark with both of them
    visible.reflected = min(visible.reflected, reflected);
    visible.diffuse = min(visible.diffuse, diffuse);
    return visible;
}

#endif

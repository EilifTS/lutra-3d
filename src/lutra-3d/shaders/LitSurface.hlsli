#ifndef LUTRA_3D_LIT_SURFACE_HLSLI
#define LUTRA_3D_LIT_SURFACE_HLSLI
#include "Brdf.hlsli"
#include "LightingParameters.hlsli"
#include "Octahedral.hlsli"

// What the instances were drawn to. The same layout as in Renderer.cpp.
struct GeometryTextures
{
    uint base_color_metallic;
    uint normal_roughness_occlusion;
    uint depth;
};

// The way from the camera to what a pixel shows, for a screen position that goes from -1 to 1 with y pointing down
float3 GetRay(LightingParameters lighting, float2 screen_position)
{
    return lighting.ray_forward + screen_position.x * lighting.ray_right + screen_position.y * lighting.ray_down;
}

// Zero where there is only sky
float LoadDepth(GeometryTextures textures, float4 pixel_position)
{
    return lgx::textures_2d[textures.depth].Load(int3(pixel_position.xy, 0)).r;
}

Surface LoadSurface(GeometryTextures textures, float4 pixel_position)
{
    const int3 pixel = int3(pixel_position.xy, 0);
    const float4 base_color_metallic = lgx::textures_2d[textures.base_color_metallic].Load(pixel);
    const float4 normal_roughness_occlusion = lgx::textures_2d[textures.normal_roughness_occlusion].Load(pixel);
    Surface surface;
    surface.normal = DecodeOctahedral(normal_roughness_occlusion.xy);
    surface.base_color = base_color_metallic.rgb;
    surface.metallic = base_color_metallic.a;
    surface.roughness = normal_roughness_occlusion.z;
    surface.occlusion = normal_roughness_occlusion.w;
    return surface;
}

#endif

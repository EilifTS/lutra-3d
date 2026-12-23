#include "Brdf.hlsli"
#include "FullscreenTriangle.hlsli"
#include "LightingParameters.hlsli"
#include "Octahedral.hlsli"
#include "Sky.hlsli"
#include "SunShadow.hlsli"

[[vk::push_constant]]
struct
{
    uint view_buffer;
    uint lighting_buffer;
    uint base_color_metallic_texture;
    uint normal_roughness_occlusion_texture;
    uint depth_texture;
} constants;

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

// Added to what is already in the target, which is the light that the surfaces give off, if the alpha is 0. Otherwise it
// replaces that.
float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const int3 pixel = int3(input.position.xy, 0);
    const float3 ray = lighting.ray_forward + input.screen_position.x * lighting.ray_right + input.screen_position.y * lighting.ray_down;

    const float depth = lgx::textures_2d[constants.depth_texture].Load(pixel).r;
    const bool is_sky = depth == 0.0;
    if (is_sky)
    {
        return float4(GetSkyColor(lighting.sky, normalize(ray)), 1.0);
    }

    const float4 base_color_metallic = lgx::textures_2d[constants.base_color_metallic_texture].Load(pixel);
    const float4 normal_roughness_occlusion = lgx::textures_2d[constants.normal_roughness_occlusion_texture].Load(pixel);
    Surface surface;
    surface.normal = DecodeOctahedral(normal_roughness_occlusion.xy);
    surface.base_color = base_color_metallic.rgb;
    surface.metallic = base_color_metallic.a;
    surface.roughness = normal_roughness_occlusion.z;
    const float occlusion = normal_roughness_occlusion.w;

    const float3 relative_position = ray * (lighting.near_plane / depth);
    const float3 to_viewer = -normalize(ray);
    const float3 sunlight = ReflectSun(lighting, surface, relative_position, to_viewer);
    const float3 skylight = ReflectSky(lighting, surface, to_viewer);
    return float4(sunlight + occlusion * skylight, 0.0);
}

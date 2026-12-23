#include "Brdf.hlsli"
#include "FullscreenTriangle.hlsli"
#include "Octahedral.hlsli"
#include "Scene.hlsli"

[[vk::push_constant]]
struct
{
    uint view_buffer;
    uint base_color_metallic_texture;
    uint normal_roughness_occlusion_texture;
    uint depth_texture;
} constants;

// Added to what is already in the target, which is the light that the surfaces give off, if the alpha is 0. Otherwise it
// replaces that.
float4 PS(FullscreenVertex input) : SV_Target0
{
    const View view = view_buffers[constants.view_buffer][0];
    const int3 pixel = int3(input.position.xy, 0);

    const float depth = lgx::textures_2d[constants.depth_texture].Load(pixel).r;
    const bool is_sky = depth == 0.0;
    if (is_sky)
    {
        return float4(view.sky_color, 1.0);
    }

    const float4 base_color_metallic = lgx::textures_2d[constants.base_color_metallic_texture].Load(pixel);
    const float4 normal_roughness_occlusion = lgx::textures_2d[constants.normal_roughness_occlusion_texture].Load(pixel);
    Surface surface;
    surface.normal = DecodeOctahedral(normal_roughness_occlusion.xy);
    surface.base_color = base_color_metallic.rgb;
    surface.metallic = base_color_metallic.a;
    surface.roughness = normal_roughness_occlusion.z;
    const float occlusion = normal_roughness_occlusion.w;

    const float3 ray = view.ray_forward + input.screen_position.x * view.ray_right + input.screen_position.y * view.ray_down;
    const float3 to_viewer = -normalize(ray);

    const float3 sunlight = ReflectDirectionalLight(surface, to_viewer, view.direction_to_sun, view.sun_illuminance);
    const float3 skylight = ReflectUniformSky(surface, to_viewer, view.sky_color);
    return float4(sunlight + occlusion * skylight, 0.0);
}

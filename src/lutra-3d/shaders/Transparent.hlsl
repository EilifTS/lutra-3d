#include "FiniteLight.hlsli"
#include "MaterialSurface.hlsli"
#include "PushConstants.h"
#include "SceneVertex.hlsli"
#include "SurfaceLighting.hlsli"

// Draws what can be seen through over everything that can not, which is lit already. There can be many of these surfaces in
// a pixel, so the light has to be worked out here and not from what the geometry pass left.

[[vk::push_constant]]
TransparentConstants constants;

struct Varyings
{
    float4 position : SV_Position;
    float3 relative_position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 texture_coordinates : TEXCOORD2;
    nointerpolation uint material_index : TEXCOORD3;
};

Varyings VS(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    const View view = view_buffers[constants.geometry.view_buffer][constants.geometry.view_index];
    const SceneVertex vertex = LoadSceneVertex(constants.geometry, view, vertex_id, instance_id);

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(vertex.relative_position, 1.0));
    output.relative_position = vertex.relative_position;
    output.normal = vertex.normal;
    output.texture_coordinates = vertex.texture_coordinates;
    output.material_index = vertex.instance.material_index;
    return output;
}

float3 ReflectLocalLights(Surface surface, float3 relative_position, float3 to_viewer)
{
    const float3 camera_position = view_buffers[constants.geometry.view_buffer][constants.geometry.view_index].camera_position;
    float3 reflected = 0.0;
    for (uint i = 0; i < constants.light_count; i++)
    {
        const LocalLight light = light_buffers[constants.light_buffer][i];
        float3 direction_from_light;
        const float3 illuminance = GetLocalLight(light, relative_position - (light.position - camera_position), direction_from_light);
        if (any(illuminance > 0.0))
        {
            reflected += ReflectDirectionalLight(surface, to_viewer, -direction_from_light, illuminance);
        }
    }
    return reflected;
}

float3 ReflectLight(Surface surface, float3 relative_position, float3 to_viewer)
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float3 sunlight = ReflectSun(constants.geometry.view_buffer, lighting, surface, relative_position, to_viewer);
    const Skylight skylight = GetSkylight(lighting, surface, to_viewer);
    const float3 reflected_skylight = surface.occlusion * ReflectSurroundings(surface, to_viewer, skylight.reflected, skylight.diffuse);
    return sunlight + reflected_skylight + ReflectLocalLights(surface, relative_position, to_viewer);
}

// How much of what is behind glass is hidden, by its color and by what is reflected instead
float GetCoverageOfGlass(Surface surface, float3 to_viewer)
{
    const SpecularShares specular = GetSpecularShares(surface, to_viewer);
    const float3 entering_light = 1.0 - specular.single_bounce - specular.more_bounces;
    return 1.0 - (1.0 - surface.opacity) * min(entering_light.r, min(entering_light.g, entering_light.b));
}

// The color is already multiplied by the alpha
float4 PS(Varyings input, bool is_front : SV_IsFrontFace) : SV_Target0
{
#ifdef IS_BACK
    if (is_front)
    {
        discard;
    }
#endif

    const Material material = material_buffers[constants.geometry.material_buffer][input.material_index];
    MaterialSurface sampled = SampleMaterial(material, input.normal, input.relative_position, input.texture_coordinates, is_front);
    if (sampled.alpha < material.alpha_cutoff)
    {
        discard;
    }

    const float3 to_viewer = -normalize(input.relative_position);
    const float opacity = material.opacity * sampled.alpha;
    if (material.is_glass != 0)
    {
        sampled.surface.opacity = opacity;
        const float3 light = ReflectLight(sampled.surface, input.relative_position, to_viewer) + sampled.emissive;
        return float4(MakeFinite(light), GetCoverageOfGlass(sampled.surface, to_viewer));
    }

    const float3 light = ReflectLight(sampled.surface, input.relative_position, to_viewer) + sampled.emissive;
    return float4(opacity * MakeFinite(light), opacity);
}

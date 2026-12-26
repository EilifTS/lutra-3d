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

float3 ReflectLight(LightingParameters lighting, Surface surface, float3 relative_position, float3 to_viewer)
{
    const float3 sunlight = ReflectSun(constants.geometry.view_buffer, lighting, surface, relative_position, to_viewer);
    const Skylight skylight = GetSkylight(lighting, surface, relative_position, to_viewer);
    const float3 camera_position = view_buffers[constants.geometry.view_buffer][constants.geometry.view_index].camera_position;
    const float3 lamplight = ReflectLocalLights(lighting, constants.light_buffer, constants.light_count, surface, camera_position, relative_position, to_viewer);
    const float3 reflected_skylight = surface.occlusion * ReflectSurroundings(surface, to_viewer, skylight.reflected, skylight.diffuse);
    return sunlight + reflected_skylight + lamplight;
}

// How much of what is behind glass is hidden, by its color and by what is reflected instead
float GetCoverageOfGlass(Surface surface, float3 to_viewer)
{
    const SpecularShares specular = GetSpecularShares(surface, to_viewer);
    const float3 entering_light = 1.0 - specular.single_bounce - specular.more_bounces;
    return 1.0 - (1.0 - surface.opacity) * min(entering_light.r, min(entering_light.g, entering_light.b));
}

struct TransparentPixel
{
    // Already multiplied by the alpha
    float4 light : SV_Target0;

    // None of it is a particle, but it hides those behind it
    float4 particle_share : SV_Target1;
};

TransparentPixel PS(Varyings input, bool is_front : SV_IsFrontFace)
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

    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float3 to_viewer = -normalize(input.relative_position);
    const bool is_glass = material.is_glass != 0;
    const float opacity = material.opacity * sampled.alpha;
    sampled.surface.opacity = is_glass ? opacity : 1.0;

    // The reflections of glass do not fade, so they already are as strong as they should be
    const float3 light = ReflectLight(lighting, sampled.surface, input.relative_position, to_viewer) + sampled.emissive;
    const float3 seen_light = (is_glass ? 1.0 : opacity) * MakeFinite(light);
    const float coverage = is_glass ? GetCoverageOfGlass(sampled.surface, to_viewer) : opacity;

    TransparentPixel output;
    output.light = float4(AddFog(lighting, seen_light, coverage, input.relative_position), coverage);
    output.particle_share = float4(0.0, 0.0, 0.0, coverage);
    return output;
}

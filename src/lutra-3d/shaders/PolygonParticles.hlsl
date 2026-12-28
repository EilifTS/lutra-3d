#include "GBuffer.hlsli"
#include "MaterialSurface.hlsli"
#include "Motion.hlsli"
#include "PushConstants.h"
#include "Scene.hlsli"

// Draws small meshes that are all matte and flat. For the shadow maps only the positions are needed.

[[vk::push_constant]]
PolygonParticleConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<PolygonParticle> polygon_particle_buffers[];

struct Varyings
{
    float4 position : SV_Position;
#ifndef IS_SHADOW
    float3 relative_position : TEXCOORD0;
    nointerpolation float3 color : TEXCOORD1;
    nointerpolation float3 emissive : TEXCOORD2;

    // The x, y and w of the clip positions in this image and the last
    float3 clip_position : TEXCOORD3;
    float3 previous_clip_position : TEXCOORD4;
#endif
};

// The quaternion can have any length, and has the real part first
float3 Rotate(float4 rotation, float3 position)
{
    const float smallest_length_squared = 1e-12;
    const float3 axis = rotation.yzw;
    const float3 around_axis = cross(axis, position);
    return position + 2.0 * (rotation.x * around_axis + cross(axis, around_axis)) / max(dot(rotation, rotation), smallest_length_squared);
}

Varyings VS(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    const View view = view_buffers[constants.view_buffer][constants.view_index];
    const PolygonParticle particle = polygon_particle_buffers[constants.particle_buffer][constants.first_particle + instance_id];
    const VertexPosition position = position_buffers[constants.position_buffer][constants.first_vertex + vertex_id];
    const float3 from_middle = particle.size * Rotate(particle.rotation, ToFloat3(position));
    const float3 relative_position = from_middle + (particle.position - view.camera_position);

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
#ifndef IS_SHADOW
    const View previous_view = view_buffers[constants.view_buffer][previous_camera_view];
    const float3 previous_relative_position = from_middle + (particle.position - particle.motion - previous_view.camera_position);
    output.relative_position = relative_position;
    output.color = particle.color;
    output.emissive = particle.emissive;
    output.clip_position = output.position.xyw;
    output.previous_clip_position = mul(previous_view.clip_from_relative, float4(previous_relative_position, 1.0)).xyw;
#endif
    return output;
}

#ifndef IS_SHADOW
GBuffer PS(Varyings input)
{
    Surface surface;
    surface.normal = GetTriangleNormal(input.relative_position);
    surface.base_color = input.color;
    surface.metallic = 0.0;
    surface.roughness = 1.0;
    surface.occlusion = 1.0;
    surface.dielectric_reflectance = usual_reflectance;
    surface.opacity = 1.0;
    return CreateGBuffer(surface, input.emissive, GetMotion(input.clip_position, input.previous_clip_position));
}
#endif

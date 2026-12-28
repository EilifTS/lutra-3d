#include "GBuffer.hlsli"
#include "MaterialSurface.hlsli"
#include "Motion.hlsli"
#include "PushConstants.h"
#include "SceneVertex.hlsli"

[[vk::push_constant]]
GeometryConstants constants;

struct Varyings
{
    float4 position : SV_Position;
    float3 relative_position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 texture_coordinates : TEXCOORD2;
    nointerpolation uint material_index : TEXCOORD3;

    // The x, y and w of the clip positions in this image and the last
    float3 clip_position : TEXCOORD4;
    float3 previous_clip_position : TEXCOORD5;
};

Varyings VS(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    const View view = view_buffers[constants.view_buffer][constants.view_index];
    const SceneVertex vertex = LoadSceneVertex(constants, view, vertex_id, instance_id);

    const View previous_view = view_buffers[constants.view_buffer][previous_camera_view];
    const Transform previous_transform = transform_buffers[constants.previous_transform_buffer][vertex.instance_index];
    const VertexPosition previous_position = position_buffers[constants.position_buffer][vertex_id + vertex.instance.previous_vertex_offset];
    const Wind wind = wind_buffers[constants.wind_buffer][previous_wind];
    const float3 previous_relative_position = GetSwayingPosition(previous_position, previous_transform, previous_view, wind, vertex.sway);

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(vertex.relative_position, 1.0));
    output.relative_position = vertex.relative_position;
    output.normal = vertex.normal;
    output.texture_coordinates = vertex.texture_coordinates;
    output.material_index = vertex.instance.material_index;
    output.clip_position = output.position.xyw;
    output.previous_clip_position = mul(previous_view.clip_from_relative, float4(previous_relative_position, 1.0)).xyw;
    return output;
}

GBuffer PS(Varyings input, bool is_front : SV_IsFrontFace)
{
    const Material material = material_buffers[constants.material_buffer][input.material_index];
    const MaterialSurface sampled = SampleMaterial(material, input.normal, input.relative_position, input.texture_coordinates, is_front);

#ifdef IS_CUTOUT
    if (sampled.alpha < material.alpha_cutoff)
    {
        discard;
    }
#endif

    return CreateGBuffer(sampled.surface, sampled.emissive, GetMotion(input.clip_position, input.previous_clip_position));
}

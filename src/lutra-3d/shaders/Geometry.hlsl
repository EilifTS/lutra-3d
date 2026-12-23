#include "Octahedral.hlsli"
#include "Scene.hlsli"

[[vk::push_constant]]
struct
{
    uint view_buffer;
    uint vertex_buffer;
    uint material_buffer;
    uint instance_buffer;
    uint draw_order_buffer;
    uint first_vertex;
    uint first_instance;
} constants;

struct Varyings
{
    float4 position : SV_Position;
    float3 normal : TEXCOORD0;
    nointerpolation uint material_index : TEXCOORD1;
};

struct GBuffer
{
    float4 base_color_metallic : SV_Target0;
    float4 normal_roughness : SV_Target1;
};

Varyings VS(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    const View view = view_buffers[constants.view_buffer][0];
    const Vertex vertex = vertex_buffers[constants.vertex_buffer][constants.first_vertex + vertex_id];
    const uint instance_index = index_buffers[constants.draw_order_buffer][constants.first_instance + instance_id];
    const Instance instance = instance_buffers[constants.instance_buffer][instance_index];

    const float3x3 rotation_and_scale = float3x3(instance.transform_rows[0].xyz, instance.transform_rows[1].xyz, instance.transform_rows[2].xyz);
    const float3 translation = float3(instance.transform_rows[0].w, instance.transform_rows[1].w, instance.transform_rows[2].w);

    // Subtracted from each other first, since both are large far away from the origin
    const float3 relative_position = mul(rotation_and_scale, vertex.position) + (translation - view.camera_position);

    // The cofactor matrix, which keeps normals perpendicular to a surface that is scaled more along one axis than another
    const float3x3 normal_matrix = float3x3(
        cross(rotation_and_scale[1], rotation_and_scale[2]),
        cross(rotation_and_scale[2], rotation_and_scale[0]),
        cross(rotation_and_scale[0], rotation_and_scale[1]));

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
    output.normal = normalize(mul(normal_matrix, DecodeOctahedral(UnpackSnorm16x2(vertex.octahedral_normal))));
    output.material_index = instance.material_index;
    return output;
}

GBuffer PS(Varyings input)
{
    const Material material = material_buffers[constants.material_buffer][input.material_index];

    GBuffer output;
    output.base_color_metallic = float4(material.base_color, material.metallic);
    output.normal_roughness = float4(EncodeOctahedral(normalize(input.normal)), material.roughness, 0.0);
    return output;
}

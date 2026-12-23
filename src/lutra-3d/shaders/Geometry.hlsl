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
    float3 relative_position : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 texture_coordinates : TEXCOORD2;
    nointerpolation uint material_index : TEXCOORD3;
};

struct GBuffer
{
    float4 base_color_metallic : SV_Target0;
    float4 normal_roughness_occlusion : SV_Target1;
    float4 light : SV_Target2;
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
    const float3 relative_position = mul(rotation_and_scale, float3(vertex.position[0], vertex.position[1], vertex.position[2])) + (translation - view.camera_position);

    // The cofactor matrix, which keeps normals perpendicular to a surface that is scaled more along one axis than another
    const float3x3 normal_matrix = float3x3(
        cross(rotation_and_scale[1], rotation_and_scale[2]),
        cross(rotation_and_scale[2], rotation_and_scale[0]),
        cross(rotation_and_scale[0], rotation_and_scale[1]));

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
    output.relative_position = relative_position;
    output.normal = normalize(mul(normal_matrix, DecodeOctahedral(UnpackSnorm16x2(vertex.octahedral_normal))));
    output.texture_coordinates = vertex.texture_coordinates;
    output.material_index = instance.material_index;
    return output;
}

static const uint no_texture = 0xFFFFFFFF;

// White without a texture
float4 SampleTexture(uint packed_texture, float2 texture_coordinates)
{
    if (packed_texture == no_texture)
    {
        return 1.0;
    }

    const uint texture_index = packed_texture & 0xFFFF;
    const uint sampler_index = packed_texture >> 16;
    return lgx::textures_2d[NonUniformResourceIndex(texture_index)].Sample(lgx::samplers[NonUniformResourceIndex(sampler_index)], texture_coordinates);
}

// Turns a direction in a normal texture into one in the scene. The directions that the texture goes in come from how the
// texture coordinates change between pixels, so that vertices do not need tangents.
float3 TurnToSurface(float3 direction, float3 normal, float3 position, float2 texture_coordinates)
{
    const float3 position_dx = ddx(position);
    const float3 position_dy = ddy(position);
    const float2 coordinates_dx = ddx(texture_coordinates);
    const float2 coordinates_dy = ddy(texture_coordinates);

    const float3 along_dx = cross(position_dy, normal);
    const float3 along_dy = cross(normal, position_dx);
    const float side = dot(position_dx, along_dx) < 0.0 ? -1.0 : 1.0;
    const float3 right = side * (coordinates_dx.x * along_dx + coordinates_dy.x * along_dy);
    const float3 down = side * (coordinates_dx.y * along_dx + coordinates_dy.y * along_dy);

    const float largest_length_squared = max(dot(right, right), dot(down, down));
    const bool has_texture_coordinates = largest_length_squared > 0.0;
    if (!has_texture_coordinates)
    {
        return normal;
    }
    return normalize((direction.x * right - direction.y * down) * rsqrt(largest_length_squared) + direction.z * normal);
}

GBuffer PS(Varyings input, bool is_front : SV_IsFrontFace)
{
    const Material material = material_buffers[constants.material_buffer][input.material_index];
    const float2 texture_coordinates = input.texture_coordinates;

    const float4 base_color = SampleTexture(material.base_color_texture, texture_coordinates);
    const float4 metallic_roughness = SampleTexture(material.metallic_roughness_texture, texture_coordinates);
    const float occlusion = SampleTexture(material.occlusion_texture, texture_coordinates).r;
    const float3 emissive = SampleTexture(material.emissive_texture, texture_coordinates).rgb;

    float3 normal = normalize(input.normal);
    if (material.normal_texture != no_texture)
    {
        float3 direction = 2.0 * SampleTexture(material.normal_texture, texture_coordinates).rgb - 1.0;
        direction.xy *= material.normal_scale;
        normal = TurnToSurface(direction, normal, input.relative_position, texture_coordinates);
    }

#ifdef IS_CUTOUT
    // Not before the textures are sampled, since the pixels next to this one need it to pick a mip
    if (base_color.a < material.alpha_cutoff)
    {
        discard;
    }
#endif

    GBuffer output;
    output.base_color_metallic = float4(material.base_color * base_color.rgb, material.metallic * metallic_roughness.b);
    output.normal_roughness_occlusion = float4(
        EncodeOctahedral(is_front ? normal : -normal),
        material.roughness * metallic_roughness.g,
        lerp(1.0, occlusion, material.occlusion_strength));
    output.light = float4(material.emissive * emissive, 0.0);
    return output;
}

#ifndef LUTRA_3D_SCENE_HLSLI
#define LUTRA_3D_SCENE_HLSLI
#include <lutra-gfx/Bindless.hlsli>

// The structs have the same layout as their counterparts in Scene.h, View.h and GeometryConstants.h
struct Vertex
{
    // An array, since a float3 would add padding to the end of the struct
    float position[3];
    uint octahedral_normal;
    float2 texture_coordinates;
};

struct Material
{
    float3 base_color;
    float metallic;
    float3 emissive;
    float roughness;

    // For SampleTexture
    uint base_color_texture;
    uint metallic_roughness_texture;
    uint normal_texture;
    uint occlusion_texture;
    uint emissive_texture;

    float normal_scale;
    float occlusion_strength;
    float alpha_cutoff;
};

// From the axes of a mesh to those of the scene
struct Transform
{
    // The last row of the matrix is always (0, 0, 0, 1)
    float4 rows[3];
};

struct Instance
{
    Transform transform;
    uint material_index;
    uint3 unused;
};

// Along the axes of a mesh
struct Box
{
    float3 center;
    float unused0;
    float3 half_size;
    float unused1;
};

// An instance that is drawn if the view can see it
struct Candidate
{
    uint instance_index;
    uint draw_index;
};

// lgx::DrawIndexedArguments
struct DrawArguments
{
    uint index_count;
    uint instance_count;
    uint first_index;
    int vertex_offset;
    uint first_instance;
};

// Of the camera or of a shadow map
struct View
{
    // From positions relative to the camera, along the axes of the scene
    row_major float4x4 clip_from_relative;

    float3 camera_position;
    float unused;
};

static const uint camera_view = 0;
static const uint first_cascade_view = 1;

// The camera of the last image, for the motion since then. It has the same jitter as the one of this image, so that what
// does not move has none.
static const uint previous_camera_view = 5;

// The push constants of the shaders that draw instances
struct GeometryConstants
{
    uint view_buffer;
    uint view_index;
    uint vertex_buffer;
    uint material_buffer;
    uint instance_buffer;
    uint previous_transform_buffer;
    uint visible_instance_buffer;
};

LGX_STORAGE_BUFFERS StructuredBuffer<Vertex> vertex_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Material> material_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Instance> instance_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Transform> transform_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<uint> index_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<View> view_buffers[];

float3x3 GetRotationAndScale(Transform transform)
{
    return float3x3(transform.rows[0].xyz, transform.rows[1].xyz, transform.rows[2].xyz);
}

float3 GetTranslation(Transform transform)
{
    return float3(transform.rows[0].w, transform.rows[1].w, transform.rows[2].w);
}

// The two translations are subtracted from each other first, since both are large far away from the origin
float3 GetRelativePosition(Vertex vertex, Transform transform, View view)
{
    const float3 position = float3(vertex.position[0], vertex.position[1], vertex.position[2]);
    return mul(GetRotationAndScale(transform), position) + (GetTranslation(transform) - view.camera_position);
}

#endif

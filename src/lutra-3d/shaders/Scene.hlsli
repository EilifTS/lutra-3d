#ifndef LUTRA_3D_SCENE_HLSLI
#define LUTRA_3D_SCENE_HLSLI
#include <lutra-gfx/Bindless.hlsli>

// The structs have the same layout as their counterparts in Scene.h and Renderer.cpp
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

struct Instance
{
    // The last row of the matrix is always (0, 0, 0, 1)
    float4 transform_rows[3];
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

struct View
{
    // From positions relative to the camera, along the axes of the scene
    row_major float4x4 clip_from_relative;

    float3 camera_position;
    float unused0;

    // The direction of a pixel is ray_forward + x * ray_right + y * ray_down, where x and y go from -1 to 1. It has the
    // length that takes it one unit away from the camera along ray_forward.
    float3 ray_forward;
    float unused1;
    float3 ray_right;
    float unused2;
    float3 ray_down;
    float unused3;

    float3 direction_to_sun;
    float unused4;
    float3 sun_illuminance;
    float unused5;
    float3 sky_color;
    float unused6;
};

LGX_STORAGE_BUFFERS StructuredBuffer<Vertex> vertex_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Material> material_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Instance> instance_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<uint> index_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<View> view_buffers[];

float3x3 GetRotationAndScale(Instance instance)
{
    return float3x3(instance.transform_rows[0].xyz, instance.transform_rows[1].xyz, instance.transform_rows[2].xyz);
}

float3 GetTranslation(Instance instance)
{
    return float3(instance.transform_rows[0].w, instance.transform_rows[1].w, instance.transform_rows[2].w);
}

#endif

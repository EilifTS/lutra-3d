#ifndef LUTRA_3D_SCENE_HLSLI
#define LUTRA_3D_SCENE_HLSLI
#include <lutra-gfx/Bindless.hlsli>

// The structs have the same layout as their counterparts in Scene.h and Renderer.cpp
struct Vertex
{
    float3 position;
    uint octahedral_normal;
};

struct Material
{
    float3 base_color;
    float metallic;
    float roughness;
    float3 unused;
};

struct Instance
{
    // The last row of the matrix is always (0, 0, 0, 1)
    float4 transform_rows[3];
    uint material_index;
    uint3 unused;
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

#endif

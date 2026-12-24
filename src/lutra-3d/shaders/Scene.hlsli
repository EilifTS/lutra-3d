#ifndef LUTRA_3D_SCENE_HLSLI
#define LUTRA_3D_SCENE_HLSLI
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

// lgx::DrawIndexedArguments
struct DrawArguments
{
    uint index_count;
    uint instance_count;
    uint first_index;
    int vertex_offset;
    uint first_instance;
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

float3 GetPosition(Vertex vertex)
{
    return float3(vertex.position[0], vertex.position[1], vertex.position[2]);
}

// The cofactor matrix, which keeps normals perpendicular to a surface that is scaled more along one axis than another
float3x3 GetNormalMatrix(float3x3 rotation_and_scale)
{
    return float3x3(
        cross(rotation_and_scale[1], rotation_and_scale[2]),
        cross(rotation_and_scale[2], rotation_and_scale[0]),
        cross(rotation_and_scale[0], rotation_and_scale[1]));
}

// The two translations are subtracted from each other first, since both are large far away from the origin
float3 GetRelativePosition(Vertex vertex, Transform transform, View view)
{
    return mul(GetRotationAndScale(transform), GetPosition(vertex)) + (GetTranslation(transform) - view.camera_position);
}

#endif

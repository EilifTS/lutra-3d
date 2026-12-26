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

LGX_STORAGE_BUFFERS StructuredBuffer<VertexPosition> position_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<VertexAttributes> attribute_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Material> material_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Instance> instance_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Transform> transform_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<uint> index_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<View> view_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<LocalLight> light_buffers[];

float3x3 GetRotationAndScale(Transform transform)
{
    return float3x3(transform.rows[0].xyz, transform.rows[1].xyz, transform.rows[2].xyz);
}

float3 GetTranslation(Transform transform)
{
    return float3(transform.rows[0].w, transform.rows[1].w, transform.rows[2].w);
}

float3 ToFloat3(VertexPosition position)
{
    return float3(position.coordinates[0], position.coordinates[1], position.coordinates[2]);
}

float2 GetTextureCoordinates(VertexAttributes attributes)
{
    return float2(attributes.texture_coordinates[0], attributes.texture_coordinates[1]);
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
float3 GetRelativePosition(VertexPosition position, Transform transform, View view)
{
    return mul(GetRotationAndScale(transform), ToFloat3(position)) + (GetTranslation(transform) - view.camera_position);
}

#endif

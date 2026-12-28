#ifndef LUTRA_3D_SCENE_VERTEX_HLSLI
#define LUTRA_3D_SCENE_VERTEX_HLSLI
#include "Octahedral.hlsli"
#include "PushConstants.h"
#include "Scene.hlsli"
#include "Sway.hlsli"

struct SceneVertex
{
    float3 relative_position;
    float3 normal;
    float2 texture_coordinates;
    uint instance_index;
    Instance instance;
    float sway;
};

// The ids include the vertex offset and first instance of the draw
SceneVertex LoadSceneVertex(GeometryConstants constants, View view, uint vertex_id, uint instance_id)
{
    const VertexPosition position = position_buffers[constants.position_buffer][vertex_id];
    const VertexAttributes attributes = attribute_buffers[constants.attribute_buffer][vertex_id];

    SceneVertex vertex;
    vertex.instance_index = index_buffers[constants.visible_instance_buffer][instance_id];
    vertex.instance = instance_buffers[constants.instance_buffer][vertex.instance_index];
    vertex.sway = material_buffers[constants.material_buffer][vertex.instance.material_index].sway;
    vertex.relative_position = GetSwayingPosition(position, vertex.instance.transform, view, wind_buffers[constants.wind_buffer][current_wind], vertex.sway);
    const float3x3 normal_matrix = GetNormalMatrix(GetRotationAndScale(vertex.instance.transform));
    vertex.normal = normalize(mul(normal_matrix, DecodeOctahedral(UnpackSnorm16x2(attributes.octahedral_normal))));
    vertex.texture_coordinates = GetTextureCoordinates(attributes);
    return vertex;
}

#endif

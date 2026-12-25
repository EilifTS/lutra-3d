#include "Octahedral.hlsli"
#include "PushConstants.h"
#include "Scene.hlsli"

[[vk::push_constant]]
SkinningConstants constants;

LGX_STORAGE_BUFFERS RWStructuredBuffer<Vertex> writable_vertex_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<JointWeights> joint_weight_buffers[];

Transform BlendJoints(JointWeights joint_weights)
{
    Transform blended = (Transform)0;
    for (uint i = 0; i < 4; i++)
    {
        const Transform joint = transform_buffers[constants.joint_buffer][constants.first_joint + joint_weights.joints[i]];
        for (uint row = 0; row < 3; row++)
        {
            blended.rows[row] += joint_weights.weights[i] * joint.rows[row];
        }
    }
    return blended;
}

uint TurnNormal(uint octahedral_normal, float3x3 rotation_and_scale)
{
    const float3 normal = mul(GetNormalMatrix(rotation_and_scale), DecodeOctahedral(UnpackSnorm16x2(octahedral_normal)));

    // Joints that turn a vertex in opposite directions can make it flat, which leaves no normal
    const bool has_normal = dot(normal, normal) > 0.0;
    return has_normal ? PackSnorm16x2(EncodeOctahedral(normal)) : octahedral_normal;
}

// Moves a vertex with its joints, after keeping where it was for the motion
[numthreads(skinning_group_size, 1, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= constants.vertex_count)
    {
        return;
    }

    const RWStructuredBuffer<Vertex> vertices = writable_vertex_buffers[constants.vertex_buffer];
    const uint index = constants.first_vertex + id.x;
    if (!constants.has_moved)
    {
        vertices[index + constants.vertex_count] = vertices[index];
        return;
    }

    const Transform transform = BlendJoints(joint_weight_buffers[constants.joint_weight_buffer][constants.first_joint_weights + id.x]);
    const float3x3 rotation_and_scale = GetRotationAndScale(transform);

    Vertex vertex = vertices[constants.first_mesh_vertex + id.x];
    const float3 position = mul(rotation_and_scale, GetPosition(vertex)) + GetTranslation(transform);
    vertex.position[0] = position.x;
    vertex.position[1] = position.y;
    vertex.position[2] = position.z;
    vertex.octahedral_normal = TurnNormal(vertex.octahedral_normal, rotation_and_scale);

    Vertex last_vertex = vertex;
    if (constants.has_last_image)
    {
        last_vertex = vertices[index];
    }
    vertices[index + constants.vertex_count] = last_vertex;
    vertices[index] = vertex;
}

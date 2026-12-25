#include "Octahedral.hlsli"
#include "PushConstants.h"
#include "Scene.hlsli"

[[vk::push_constant]]
SkinningConstants constants;

LGX_STORAGE_BUFFERS RWStructuredBuffer<VertexPosition> writable_position_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<VertexAttributes> writable_attribute_buffers[];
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

    const RWStructuredBuffer<VertexPosition> positions = writable_position_buffers[constants.position_buffer];
    const uint index = constants.first_vertex + id.x;
    if (!constants.has_moved)
    {
        positions[index + constants.vertex_count] = positions[index];
        return;
    }

    const Transform transform = BlendJoints(joint_weight_buffers[constants.joint_weight_buffer][constants.first_joint_weights + id.x]);
    const float3x3 rotation_and_scale = GetRotationAndScale(transform);

    const uint mesh_index = constants.first_mesh_vertex + id.x;
    const float3 moved = mul(rotation_and_scale, ToFloat3(positions[mesh_index])) + GetTranslation(transform);
    VertexPosition position;
    position.coordinates[0] = moved.x;
    position.coordinates[1] = moved.y;
    position.coordinates[2] = moved.z;

    VertexPosition last_position = position;
    if (constants.has_last_image)
    {
        last_position = positions[index];
    }
    positions[index + constants.vertex_count] = last_position;
    positions[index] = position;

    const RWStructuredBuffer<VertexAttributes> attributes = writable_attribute_buffers[constants.attribute_buffer];
    VertexAttributes turned = attributes[mesh_index];
    turned.octahedral_normal = TurnNormal(turned.octahedral_normal, rotation_and_scale);
    attributes[index] = turned;
}

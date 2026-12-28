#include "PushConstants.h"
#include "Scene.hlsli"
#include "Sway.hlsli"

[[vk::push_constant]]
CullingConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<Candidate> candidate_buffers[];
LGX_STORAGE_BUFFERS StructuredBuffer<Box> box_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<DrawArguments> draw_arguments_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<uint> visible_instance_buffers[];

// Whether all of the box is on the outside of one of the planes around what the view sees. That misses some boxes near
// the corners of the view, but never leaves out one that can be seen. The near plane is the last of the six, so that it is
// left out with a plane count of five.
bool IsOutsideOfView(Box box, Instance instance, View view, Wind wind)
{
    const float3x3 rotation_and_scale = GetRotationAndScale(instance.transform);
    const float3 center = mul(rotation_and_scale, box.center) + (GetTranslation(instance.transform) - view.camera_position);

    const float highest = dot(rotation_and_scale[1], box.center) + dot(abs(rotation_and_scale[1]), box.half_size);
    const float sway = material_buffers[constants.material_buffer][instance.material_index].sway;
    const float largest_sway = GetLargestSway(wind, sway, highest);

    // A position is inside when -w <= x <= w, -w <= y <= w and 0 <= z <= w after clip_from_relative
    const float4x4 clip = view.clip_from_relative;
    const float4 planes[6] = { clip[3] + clip[0], clip[3] - clip[0], clip[3] + clip[1], clip[3] - clip[1], clip[2], clip[3] - clip[2] };
    for (uint i = 0; i < constants.plane_count; i++)
    {
        const float center_distance = dot(planes[i], float4(center, 1.0));
        const float reach = dot(abs(mul(planes[i].xyz, rotation_and_scale)), box.half_size) + length(planes[i].xyz) * largest_sway;
        if (center_distance + reach < 0.0)
        {
            return true;
        }
    }
    return false;
}

// Adds the instances that can be seen to their draws, which start without any
[numthreads(culling_group_size, 1, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= constants.candidate_count)
    {
        return;
    }

    const Candidate candidate = candidate_buffers[constants.candidate_buffer][id.x];
    const Instance instance = instance_buffers[constants.instance_buffer][candidate.instance_index];
    const Box box = box_buffers[constants.draw_box_buffer][candidate.draw_index];
    const View view = view_buffers[constants.view_buffer][constants.view_index];
    if (IsOutsideOfView(box, instance, view, wind_buffers[constants.wind_buffer][current_wind]))
    {
        return;
    }

    uint visible_count_before;
    InterlockedAdd(draw_arguments_buffers[constants.draw_arguments_buffer][candidate.draw_index].instance_count, 1, visible_count_before);
    const uint first_instance = draw_arguments_buffers[constants.draw_arguments_buffer][candidate.draw_index].first_instance;
    visible_instance_buffers[constants.visible_instance_buffer][first_instance + visible_count_before] = candidate.instance_index;
}

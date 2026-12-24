#include "PushConstants.h"
#include "Scene.hlsli"

[[vk::push_constant]]
InstanceUpdatesConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<InstanceUpdate> update_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<Instance> writable_instance_buffers[];
LGX_STORAGE_BUFFERS RWStructuredBuffer<Transform> writable_transform_buffers[];

// Replaces an instance, after keeping where it was for the motion. Each instance only has one update.
[numthreads(instance_updates_group_size, 1, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= constants.update_count)
    {
        return;
    }

    const InstanceUpdate update = update_buffers[constants.update_buffer][id.x];
    const RWStructuredBuffer<Instance> instances = writable_instance_buffers[constants.instance_buffer];

    Transform previous_transform = update.transform;
    if (update.was_added == 0)
    {
        previous_transform = instances[update.instance_index].transform;
    }
    writable_transform_buffers[constants.previous_transform_buffer][update.instance_index] = previous_transform;

    Instance instance = (Instance)0;
    instance.transform = update.transform;
    instance.material_index = update.material_index;
    instance.previous_vertex_offset = update.previous_vertex_offset;
    instances[update.instance_index] = instance;
}

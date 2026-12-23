#ifndef LUTRA_3D_LOCAL_LIGHTS_HLSLI
#define LUTRA_3D_LOCAL_LIGHTS_HLSLI
#include <lutra-gfx/Bindless.hlsli>

// The same layout as Scene::GpuLight
struct LocalLight
{
    float3 position;

    // Zero for a light that was removed
    float range;
    float3 intensity;

    // The light is saturate(cosine * cone_scale + cone_offset) squared, for the cosine of the angle from the direction
    float cone_scale;
    float3 direction;
    float cone_offset;
};

LGX_STORAGE_BUFFERS StructuredBuffer<LocalLight> light_buffers[];

// How much light reaches a surface that faces the light
float3 GetIlluminance(LocalLight light, float distance, float3 direction_from_light)
{
    const float share_of_range = distance / light.range;
    const float fade_at_range = saturate(1.0 - pow(share_of_range, 4.0));
    const float cone = saturate(dot(direction_from_light, light.direction) * light.cone_scale + light.cone_offset);
    return light.intensity * (fade_at_range * fade_at_range * cone * cone / (distance * distance));
}

#endif

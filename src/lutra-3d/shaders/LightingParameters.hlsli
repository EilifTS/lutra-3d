#ifndef LUTRA_3D_LIGHTING_PARAMETERS_HLSLI
#define LUTRA_3D_LIGHTING_PARAMETERS_HLSLI
#include "Scene.hlsli"
#include "Sky.hlsli"

// The shadow maps, from the one that covers the least around the camera to the one that covers the most
static const uint cascade_count = 4;
static const float shadow_map_size = 2048.0;

// The layout is the same as that of GpuLighting in Renderer.cpp
struct LightingParameters
{
    // The direction of a pixel is ray_forward + x * ray_right + y * ray_down, where x and y go from -1 to 1. It has the
    // length that takes it one unit away from the camera along ray_forward.
    float3 ray_forward;
    float near_plane;
    float3 ray_right;
    float unused0;
    float3 ray_down;
    float unused1;

    float3 direction_to_sun;
    float shadow_distance;
    float3 sun_illuminance;
    uint sky_weights_texture;
    Sky sky;

    uint4 shadow_maps;

    // The width of a texel in the scene, for each shadow map
    float4 shadow_texel_sizes;
};

LGX_STORAGE_BUFFERS StructuredBuffer<LightingParameters> lighting_buffers[];

#endif

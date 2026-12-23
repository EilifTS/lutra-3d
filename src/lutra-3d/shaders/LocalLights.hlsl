#include "LitSurface.hlsli"

// Draws a shape around everything that a light can reach. Only its far side is drawn, since the camera can be inside of it,
// and only where that is behind a surface. Every pixel is covered at most once, as the shape is convex.

// The same layout as Scene::GpuLight
struct LocalLight
{
    float3 position;

    // Zero for a light that was removed, which makes its shape empty
    float range;
    float3 intensity;

    // The light is saturate(cosine * cone_scale + cone_offset) squared, for the cosine of the angle from the direction.
    // The scale is zero for a point light.
    float cone_scale;
    float3 direction;
    float cone_offset;
};

LGX_STORAGE_BUFFERS StructuredBuffer<LocalLight> light_buffers[];

[[vk::push_constant]]
struct
{
    GeometryTextures textures;
    uint view_buffer;
    uint lighting_buffer;
    uint light_buffer;
} constants;

// The shape consists of rings around the direction of the light. They go from the direction to the edge of the cone, and
// then back to the light. For a point light they go all the way around instead. Renderer.cpp has the same counts.
static const uint ring_count = 5;
static const uint side_count = 12;

float GetOuterAngle(LocalLight light)
{
    const bool is_point_light = light.cone_scale == 0.0;
    return is_point_light ? pi : acos(-light.cone_offset / light.cone_scale);
}

// Relative to the light, along the axes of the scene
float3 GetShapeVertex(LocalLight light, uint ring, uint side)
{
    const bool is_point_light = light.cone_scale == 0.0;
    const uint edge_ring = ring_count - 1;
    if (ring == ring_count && !is_point_light)
    {
        return 0.0;
    }

    // The flat sides are nearer to the light than the vertices, so these are moved out to keep everything inside
    const float side_shrinkage = cos(pi / side_count);
    const float outer_angle = GetOuterAngle(light);
    const float widened_angle = is_point_light ? pi : atan2(sin(outer_angle), cos(outer_angle) * side_shrinkage);
    const float ring_shrinkage = cos(0.5 * widened_angle / edge_ring);
    const float distance = light.range / (side_shrinkage * ring_shrinkage);

    const float ring_angle = widened_angle * min(ring, edge_ring) / edge_ring;
    const float side_angle = 2.0 * pi * (side % side_count) / side_count;
    const float3 forward = is_point_light ? float3(0.0, 0.0, 1.0) : light.direction;
    const float3 right = normalize(cross(forward, abs(forward.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    const float3 up = cross(right, forward);
    return distance * (cos(ring_angle) * forward + sin(ring_angle) * (cos(side_angle) * right + sin(side_angle) * up));
}

struct LightVertex
{
    float4 position : SV_Position;
    nointerpolation uint light_index : TEXCOORD0;
};

LightVertex VS(uint vertex_id : SV_VertexID, uint light_index : SV_InstanceID)
{
    // Two triangles between each ring and the next, which go clockwise when seen from the inside
    static const uint2 corners[6] = { uint2(0, 0), uint2(1, 1), uint2(1, 0), uint2(0, 0), uint2(0, 1), uint2(1, 1) };
    const uint square = vertex_id / 6;
    const uint2 corner = corners[vertex_id % 6];
    const uint ring = square / side_count + corner.x;
    const uint side = square % side_count + corner.y;

    const LocalLight light = light_buffers[constants.light_buffer][light_index];
    const View view = view_buffers[constants.view_buffer][camera_view];
    const float3 relative_position = GetShapeVertex(light, ring, side) + (light.position - view.camera_position);

    LightVertex output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
    output.light_index = light_index;
    return output;
}

// How much light reaches a surface that faces the light
float3 GetIlluminance(LocalLight light, float distance, float3 direction_from_light)
{
    const float share_of_range = distance / light.range;
    const float fade_at_range = saturate(1.0 - pow(share_of_range, 4.0));
    const float cone = saturate(dot(direction_from_light, light.direction) * light.cone_scale + light.cone_offset);
    return light.intensity * (fade_at_range * fade_at_range * cone * cone / (distance * distance));
}

// Added to what is already in the target
float4 PS(LightVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const LocalLight light = light_buffers[constants.light_buffer][input.light_index];
    const float3 camera_position = view_buffers[constants.view_buffer][camera_view].camera_position;

    float2 target_size;
    lgx::textures_2d[constants.textures.depth].GetDimensions(target_size.x, target_size.y);
    const float3 ray = GetRay(lighting, 2.0 * input.position.xy / target_size - 1.0);
    const float3 relative_position = ray * (lighting.near_plane / LoadDepth(constants.textures, input.position));
    const float3 position_from_light = relative_position - (light.position - camera_position);

    // Keeps the light from getting infinitely bright
    const float smallest_distance = 0.01;
    const float distance = max(length(position_from_light), smallest_distance);
    if (distance >= light.range)
    {
        discard;
    }

    const float3 direction_from_light = position_from_light / distance;
    const float3 illuminance = GetIlluminance(light, distance, direction_from_light);
    if (all(illuminance == 0.0))
    {
        discard;
    }

    const Surface surface = LoadSurface(constants.textures, input.position);
    return float4(ReflectDirectionalLight(surface, -normalize(ray), -direction_from_light, illuminance), 0.0);
}

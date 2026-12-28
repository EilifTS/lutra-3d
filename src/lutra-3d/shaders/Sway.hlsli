#ifndef LUTRA_3D_SWAY_HLSLI
#define LUTRA_3D_SWAY_HLSLI
#include "Scene.hlsli"

LGX_STORAGE_BUFFERS StructuredBuffer<Wind> wind_buffers[];

// The lean is the angle that a position has turned by around the foot. Not even a storm bends anything into the ground.
float LimitLean(float lean)
{
    const float largest_lean = 1.0;
    return min(lean, largest_lean);
}

// From 0 to 1, in long and short waves that move with the wind
float GetGust(Wind wind, float2 position)
{
    const float full_turn = 6.2831853;
    const float long_wave_length = 13.0;
    const float short_wave_length = 5.0;
    const float2 short_wave_direction = float2(0.8 * wind.direction.x - 0.6 * wind.direction.y, 0.6 * wind.direction.x + 0.8 * wind.direction.y);
    const float long_wave = sin(full_turn * (dot(position, wind.direction) / long_wave_length - wind.long_wave_turns));
    const float short_wave = sin(full_turn * (dot(position, short_wave_direction) / short_wave_length - wind.short_wave_turns));
    return 0.5 + 0.35 * long_wave + 0.15 * short_wave;
}

// Relative to the camera. The way from the foot to the position becomes a part of a circle that is as long as before, so
// nothing is stretched.
float3 GetSwayingPosition(VertexPosition position, Transform transform, View view, Wind wind, float sway)
{
    const float3 relative_position = GetRelativePosition(position, transform, view);
    const float height = relative_position.y - (GetTranslation(transform).y - view.camera_position.y);
    const bool can_sway = sway > 0.0 && wind.strength > 0.0 && height > 0.0;
    if (!can_sway)
    {
        return relative_position;
    }

    const float lean = LimitLean(sway * wind.strength * GetGust(wind, relative_position.xz + view.camera_position.xz) * height);
    const float smallest_lean = 1e-4;
    const float distance_from_foot = lean > smallest_lean ? height * sin(lean) / lean : height;
    const float2 way = distance_from_foot * sin(lean) * wind.direction;
    return relative_position + float3(way.x, distance_from_foot * cos(lean) - height, way.y);
}

// How far the wind can move anything up to this height
float GetLargestSway(Wind wind, float sway, float height)
{
    return height > 0.0 ? LimitLean(sway * wind.strength * height) * height : 0.0;
}

#endif

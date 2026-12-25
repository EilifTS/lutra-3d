#include "FullscreenTriangle.hlsli"
#include "PushConstants.h"
#include "RelativePosition.hlsli"

// How much of the light from the sky reaches a pixel past what is around it. This is ground truth ambient occlusion, from
// "Practical Realtime Strategies for Accurate Indirect Occlusion" by Jimenez et al. It cuts what is above the surface into
// slices that contain the direction to the camera, and looks for the horizon at both sides of each one in the depth.

[[vk::push_constant]]
AmbientOcclusionConstants constants;

static const uint slice_count = 2;
static const uint step_count = 6;
static const float half_pi = 0.5 * pi;

// What is left of the other direction without the part that goes along the first one
float3 GetDirectionAcross(float3 direction, float3 other_direction)
{
    return normalize(other_direction - dot(other_direction, direction) * direction);
}

// The light from between the direction to the camera and a horizon, as a share of what the whole slice gets
float GetLightUpTo(float horizon, float normal_angle)
{
    return 0.25 * (cos(normal_angle) - cos(2.0 * horizon - normal_angle) + 2.0 * horizon * sin(normal_angle));
}

// What is seen in a pixel, and how far from it something can be to still hide the sky
struct SeenPoint
{
    int2 pixel;
    float3 position;
    float3 to_viewer;
    float reach;
    float reach_in_pixels;

    // Between zero and one, for where the steps to the horizon are
    float step_offset;
};

// The angles in it go from the direction to the camera towards the way that it goes along
struct Slice
{
    float3 along;
    float2 along_image;
    float3 across;
    float normal_angle;

    // How much of the normal is in the slice, which is zero if it points straight across
    float normal_share;

    // Along the surface, and one unit further across the slice
    float3 across_on_surface;
};

// The cosine of the angle between the direction to the camera and the horizon. The side is 1 for the one that the slice goes
// along, and -1 for the other.
float FindHorizon(LightingParameters lighting, float2 image_size, SeenPoint seen, Slice slice, float side, float open_horizon)
{
    float horizon = open_horizon;
    for (uint i = 0; i < step_count; i++)
    {
        // More steps near the pixel, where what is there hides the most. The pixel itself is not a step.
        const float share = (i + seen.step_offset) / step_count;
        const float distance_in_pixels = max(share * share * seen.reach_in_pixels, 1.0);
        const int2 step_pixel = seen.pixel + int2(round(side * distance_in_pixels * slice.along_image));
        if (any(step_pixel < 0) || any(step_pixel >= int2(image_size)))
        {
            break;
        }

        float3 step_position;
        if (!LoadRelativePosition(constants.textures, lighting, step_pixel, image_size, step_position))
        {
            continue;
        }

        // The middle of a pixel is often a bit beside the slice. Without this, a tilted surface would seem to hide the sky from
        // itself.
        const float3 to_step = step_position - seen.position;
        const float3 to_step_in_slice = to_step - dot(to_step, slice.across) * slice.across_on_surface;
        const bool is_on_other_side = side * dot(to_step_in_slice, slice.along) <= 0.0;
        if (is_on_other_side)
        {
            continue;
        }

        const float share_without_fading = 0.4;
        const float weight = saturate((1.0 - length(to_step) / seen.reach) / (1.0 - share_without_fading));
        horizon = max(horizon, lerp(open_horizon, dot(normalize(to_step_in_slice), seen.to_viewer), weight));
    }

    // Rounding can make it more than one, which is not a cosine
    return min(horizon, 1.0);
}

// Along the axes of the image, where x and y are one at its edges for everything that is one unit ahead
struct ImageAxes
{
    float3 right;
    float3 down;
    float3 forward;
};

ImageAxes GetImageAxes(LightingParameters lighting)
{
    ImageAxes axes;
    axes.right = lighting.ray_right / dot(lighting.ray_right, lighting.ray_right);
    axes.down = lighting.ray_down / dot(lighting.ray_down, lighting.ray_down);
    axes.forward = normalize(cross(lighting.ray_right, lighting.ray_down));
    return axes;
}

Slice GetSlice(ImageAxes axes, float2 image_size, SeenPoint seen, float3 normal, float3 along)
{
    Slice slice;
    slice.along = along;
    const float2 image_position = float2(dot(seen.position, axes.right), dot(seen.position, axes.down)) / dot(seen.position, axes.forward);
    const float2 along_screen = float2(dot(along, axes.right), dot(along, axes.down)) - dot(along, axes.forward) * image_position;
    slice.along_image = normalize(along_screen * image_size);
    slice.across = cross(along, seen.to_viewer);

    const float3 normal_in_slice = normal - dot(normal, slice.across) * slice.across;
    slice.normal_share = length(normal_in_slice);
    slice.normal_angle = sign(dot(normal_in_slice, along)) * acos(saturate(dot(normal_in_slice, seen.to_viewer) / slice.normal_share));
    slice.across_on_surface = (slice.across - dot(slice.across, normal) * normal) / (slice.normal_share * slice.normal_share);
    return slice;
}

float GetLightVisibility(LightingParameters lighting, ImageAxes axes, float2 image_size, SeenPoint seen, float3 normal, float direction_pattern)
{
    const float3 right = GetDirectionAcross(seen.to_viewer, lighting.ray_right);
    const float3 up = cross(seen.to_viewer, right);
    float light = 0.0;
    float open_light = 0.0;
    for (uint i = 0; i < slice_count; i++)
    {
        const float slice_angle = pi * (i + direction_pattern) / slice_count;
        const Slice slice = GetSlice(axes, image_size, seen, normal, cos(slice_angle) * right + sin(slice_angle) * up);
        if (slice.normal_share == 0.0)
        {
            continue;
        }

        const float open_horizon = slice.normal_angle + half_pi;
        const float opposite_open_horizon = slice.normal_angle - half_pi;
        const float horizon = acos(FindHorizon(lighting, image_size, seen, slice, 1.0, cos(open_horizon)));
        const float opposite_horizon = -acos(FindHorizon(lighting, image_size, seen, slice, -1.0, cos(opposite_open_horizon)));
        light += slice.normal_share * (GetLightUpTo(horizon, slice.normal_angle) + GetLightUpTo(opposite_horizon, slice.normal_angle));
        open_light += slice.normal_share * (GetLightUpTo(open_horizon, slice.normal_angle) + GetLightUpTo(opposite_open_horizon, slice.normal_angle));
    }

    // The slices alone do not add up to all of the light, so this compares them to the same ones without anything around
    return open_light > 0.0 ? saturate(light / open_light) : 1.0;
}

// The cosine of the angle from the middle to the side of a cone with most of the reflection. This is from "Practical Realtime
// Strategies for Accurate Indirect Occlusion" too.
float GetCosineOfReflectionWidth(float roughness)
{
    return pow(10.0, -roughness * roughness);
}

// How much of a reflection is on the visible side of a horizon
float GetShareBefore(float horizon, float reflection_angle, float reflection_width)
{
    return smoothstep(-reflection_width, reflection_width, horizon - reflection_angle);
}

// How far to the side of the main direction to look, for a pattern between zero and one. This is the inverse of
// GetShareBefore, so that a horizon at the side of the reflection hides as much as one across it.
float GetSidewaysAngle(float pattern, float reflection_width)
{
    return -2.0 * sin(asin(1.0 - 2.0 * pattern) / 3.0) * reflection_width;
}

// The way that a slice has to go to contain a direction. Every slice contains the one to the viewer.
float3 GetWayTowards(float3 direction, float3 to_viewer, float3 way_if_towards_viewer)
{
    const bool is_towards_viewer = dot(direction, to_viewer) > 0.9999;
    return GetDirectionAcross(to_viewer, is_towards_viewer ? way_if_towards_viewer : direction);
}

// How much of what the surface reflects to the viewer is not hidden by what is around it. A slice through the reflection
// shows what is in the way of it.
float GetReflectionVisibility(LightingParameters lighting, ImageAxes axes, float2 image_size, SeenPoint seen, Surface surface, float light_visibility, float pattern)
{
    const float3 main_reflection = GetMainReflection(surface, seen.to_viewer);
    const float3 sideways = cross(GetWayTowards(main_reflection, seen.to_viewer, lighting.ray_right), seen.to_viewer);
    const float sideways_angle = GetSidewaysAngle(pattern, acos(GetCosineOfReflectionWidth(surface.roughness)));
    const float3 reflection = cos(sideways_angle) * main_reflection + sin(sideways_angle) * sideways;

    const Slice slice = GetSlice(axes, image_size, seen, surface.normal, GetWayTowards(reflection, seen.to_viewer, lighting.ray_right));
    const float open_horizon = slice.normal_angle + half_pi;
    const float horizon = acos(FindHorizon(lighting, image_size, seen, slice, 1.0, cos(open_horizon)));

    // The reflection of a mirror is more narrow than what the few steps along the slice can find
    const float smallest_roughness = 0.1;
    const float cosine_of_width = GetCosineOfReflectionWidth(max(surface.roughness, smallest_roughness));
    const float width = acos(cosine_of_width);
    const float angle = acos(clamp(dot(reflection, seen.to_viewer), -1.0, 1.0));
    const float visibility_along_slice = saturate(GetShareBefore(horizon, angle, width) / GetShareBefore(open_horizon, angle, width));

    // A wide reflection also goes far to the sides of the slice, much like the light from everywhere
    const float share_from_everywhere = 1.0 - cosine_of_width;
    return lerp(visibility_along_slice, light_visibility, share_from_everywhere);
}

// The visibility of the light from everywhere is in the first channel, and that of the reflection in the second
float4 PS(FullscreenVertex input) : SV_Target0
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const int2 pixel = int2(input.position.xy);
    float2 image_size;
    lgx::textures_2d[constants.textures.depth].GetDimensions(image_size.x, image_size.y);

    SeenPoint seen;
    seen.pixel = pixel;
    if (!LoadRelativePosition(constants.textures, lighting, pixel, image_size, seen.position))
    {
        return 1.0;
    }
    seen.to_viewer = -normalize(seen.position);

    // Large steps are slow, since the pixels that they read are far from each other in memory
    const ImageAxes axes = GetImageAxes(lighting);
    const float largest_reach_in_pixels = 0.25 * image_size.y;
    const float pixels_per_unit = 0.5 * image_size.y * length(axes.down) / dot(seen.position, axes.forward);
    seen.reach_in_pixels = min(constants.distance * pixels_per_unit, largest_reach_in_pixels);
    seen.reach = seen.reach_in_pixels / pixels_per_unit;
    if (seen.reach_in_pixels < 1.0)
    {
        return 1.0;
    }

    // Every pixel out of four by four looks in other directions, which AmbientOcclusionBlur.hlsl averages. With
    // temporal antialiasing it also looks in other directions in every image, which helps where that has few pixels to average.
    const float direction_pattern = frac(((((pixel.x + pixel.y) & 3) << 2) + (pixel.x & 3) + 0.5) / 16.0 + constants.direction_shift);
    seen.step_offset = frac((((pixel.y - pixel.x) & 3) + 0.5) / 4.0 + constants.step_shift);

    const Surface surface = LoadSurface(constants.textures, input.position);
    const float light_visibility = GetLightVisibility(lighting, axes, image_size, seen, surface.normal, direction_pattern);
    const float reflection_visibility = GetReflectionVisibility(lighting, axes, image_size, seen, surface, light_visibility, direction_pattern);
    return float4(light_visibility, reflection_visibility, 0.0, 1.0);
}

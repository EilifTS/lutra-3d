#include "FullscreenTriangle.hlsli"
#include "PushConstants.h"
#include "RelativePosition.hlsli"

// How much of the light from the sky reaches a pixel past what is around it. This is ground truth ambient occlusion, from
// "Practical Realtime Strategies for Accurate Indirect Occlusion" by Jimenez et al. It cuts what is above the surface into
// slices that contain the direction to the camera, and looks for the horizon at both sides of each one in the depth.

[[vk::push_constant]]
AmbientOcclusionConstants constants;

static const uint slice_count = 3;
static const uint step_count = 4;
static const float half_pi = 0.5 * pi;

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

struct Slice
{
    float3 along;
    float2 along_image;
    float3 across;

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

float PS(FullscreenVertex input) : SV_Target0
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

    // Along the axes of the image, where x and y are one at its edges
    const float3 image_right = lighting.ray_right / dot(lighting.ray_right, lighting.ray_right);
    const float3 image_down = lighting.ray_down / dot(lighting.ray_down, lighting.ray_down);
    const float3 forward = normalize(cross(lighting.ray_right, lighting.ray_down));
    const float distance_ahead = dot(seen.position, forward);
    const float2 image_position = float2(dot(seen.position, image_right), dot(seen.position, image_down)) / distance_ahead;

    // Large steps are slow, since the pixels that they read are far from each other in memory
    const float largest_reach_in_pixels = 0.25 * image_size.y;
    const float pixels_per_unit = 0.5 * image_size.y * length(image_down) / distance_ahead;
    seen.reach_in_pixels = min(constants.distance * pixels_per_unit, largest_reach_in_pixels);
    seen.reach = seen.reach_in_pixels / pixels_per_unit;
    if (seen.reach_in_pixels < 1.0)
    {
        return 1.0;
    }

    // Every pixel out of four by four looks in other directions, which AmbientOcclusionBlur.hlsl averages
    const float slice_offset = ((((pixel.x + pixel.y) & 3) << 2) + (pixel.x & 3) + 0.5) / 16.0;
    seen.step_offset = (((pixel.y - pixel.x) & 3) + 0.5) / 4.0;

    const float3 normal = LoadSurface(constants.textures, input.position).normal;
    const float3 right = normalize(lighting.ray_right - dot(lighting.ray_right, seen.to_viewer) * seen.to_viewer);
    const float3 up = cross(seen.to_viewer, right);
    float light = 0.0;
    float open_light = 0.0;
    for (uint i = 0; i < slice_count; i++)
    {
        const float slice_angle = pi * (i + slice_offset) / slice_count;
        Slice slice;
        slice.along = cos(slice_angle) * right + sin(slice_angle) * up;
        const float2 along_screen = float2(dot(slice.along, image_right), dot(slice.along, image_down)) - dot(slice.along, forward) * image_position;
        slice.along_image = normalize(along_screen * image_size);
        slice.across = cross(slice.along, seen.to_viewer);

        const float3 normal_in_slice = normal - dot(normal, slice.across) * slice.across;
        const float normal_share = length(normal_in_slice);
        if (normal_share == 0.0)
        {
            continue;
        }
        slice.across_on_surface = (slice.across - dot(slice.across, normal) * normal) / (normal_share * normal_share);

        // Angles go from the direction to the camera towards the slice
        const float normal_angle = sign(dot(normal_in_slice, slice.along)) * acos(saturate(dot(normal_in_slice, seen.to_viewer) / normal_share));
        const float open_horizon = normal_angle + half_pi;
        const float opposite_open_horizon = normal_angle - half_pi;
        const float horizon = acos(FindHorizon(lighting, image_size, seen, slice, 1.0, cos(open_horizon)));
        const float opposite_horizon = -acos(FindHorizon(lighting, image_size, seen, slice, -1.0, cos(opposite_open_horizon)));
        light += normal_share * (GetLightUpTo(horizon, normal_angle) + GetLightUpTo(opposite_horizon, normal_angle));
        open_light += normal_share * (GetLightUpTo(open_horizon, normal_angle) + GetLightUpTo(opposite_open_horizon, normal_angle));
    }

    // The slices alone do not add up to all of the light, so this compares them to the same ones without anything around
    return open_light > 0.0 ? saturate(light / open_light) : 1.0;
}

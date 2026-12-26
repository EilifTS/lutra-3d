#include "FullscreenTriangle.hlsli"
#include "LitSurface.hlsli"
#include "Motion.hlsli"
#include "PushConstants.h"

// Blends each image with those before it. The camera is moved by less than a pixel between them, so after some images
// every pixel is the average of what is inside of it.

[[vk::push_constant]]
TemporalAntialiasingConstants constants;

static const float largest_light = 65504.0;

// Colors are blended as they are about to be seen, since one very bright pixel would hide all the others in an average
// of the light. This is a simple tone mapping that can be undone.
float3 Compress(float3 light)
{
    const float3 exposed = min(light, largest_light) * constants.exposure;
    return exposed / (1.0 + max(exposed.r, max(exposed.g, exposed.b)));
}

float3 Decompress(float3 color)
{
    // Very bright colors can be rounded to one
    const float divisor = max(1.0 - max(color.r, max(color.g, color.b)), 1e-7);
    return min(color / (divisor * constants.exposure), largest_light);
}

// Brightness and two differences between colors, which changes in the brightness alone do not affect
float3 YCoCgFromRgb(float3 color)
{
    return float3(dot(color, float3(0.25, 0.5, 0.25)), dot(color, float3(0.5, 0.0, -0.5)), dot(color, float3(-0.25, 0.5, -0.25)));
}

float3 RgbFromYCoCg(float3 color)
{
    return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
}

float3 LoadColor(int2 pixel)
{
    // One of these would stay in the history forever
    const float3 light = lgx::textures_2d[constants.light_texture].Load(int3(pixel, 0)).rgb;
    return any(isnan(light)) ? 0.0 : YCoCgFromRgb(Compress(light));
}

// The motion of what is nearest to the camera around a pixel, so that the smooth edge of something moves with it
float2 GetMotionAround(int2 pixel, int2 last_pixel)
{
    static const int2 offsets[5] = { int2(0, 0), int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1) };
    int2 nearest_pixel = pixel;
    float nearest_depth = -1.0;
    for (uint i = 0; i < 5; i++)
    {
        const int2 neighbor = clamp(pixel + offsets[i], 0, last_pixel);
        const float depth = lgx::textures_2d[constants.depth_texture].Load(int3(neighbor, 0)).r;
        if (depth > nearest_depth)
        {
            nearest_depth = depth;
            nearest_pixel = neighbor;
        }
    }

    const bool is_sky = nearest_depth == 0.0;
    if (!is_sky)
    {
        return lgx::textures_2d[constants.motion_texture].Load(int3(nearest_pixel, 0)).rg;
    }

    // The sky is infinitely far away, so only the rotation of the camera moves it
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float2 screen_position = 2.0 * (pixel + 0.5) / (last_pixel + 1.0) - 1.0;
    const float4 direction = float4(GetRay(lighting, screen_position), 0.0);
    const View previous_view = view_buffers[constants.view_buffer][previous_camera_view];
    return GetMotion(float3(screen_position, 1.0), mul(previous_view.clip_from_relative, direction).xyw);
}

// Catmull-Rom interpolation, which stays sharp when it is repeated for every image. Reading between the texels combines
// the 16 of them into nine, and the four at the corners matter too little to be read.
float3 SampleHistory(float2 position, float2 size)
{
    const float2 texel_position = position * size;
    const float2 middle = floor(texel_position - 0.5) + 0.5;
    const float2 f = texel_position - middle;

    const float2 weight0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 weight1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 weight2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 weight3 = f * f * (-0.5 + 0.5 * f);
    const float2 weight12 = weight1 + weight2;

    const float2 position0 = (middle - 1.0) / size;
    const float2 position12 = (middle + weight2 / weight12) / size;
    const float2 position3 = (middle + 2.0) / size;

    const Texture2D history = lgx::textures_2d[constants.history_texture];
    const SamplerState linear_sampler = lgx::samplers[lgx::linear_clamp];
    float4 sum = 0.0;
    sum += float4(history.SampleLevel(linear_sampler, float2(position12.x, position0.y), 0.0).rgb, 1.0) * weight12.x * weight0.y;
    sum += float4(history.SampleLevel(linear_sampler, float2(position0.x, position12.y), 0.0).rgb, 1.0) * weight0.x * weight12.y;
    sum += float4(history.SampleLevel(linear_sampler, position12, 0.0).rgb, 1.0) * weight12.x * weight12.y;
    sum += float4(history.SampleLevel(linear_sampler, float2(position3.x, position12.y), 0.0).rgb, 1.0) * weight3.x * weight12.y;
    sum += float4(history.SampleLevel(linear_sampler, float2(position12.x, position3.y), 0.0).rgb, 1.0) * weight12.x * weight3.y;
    return max(sum.rgb / sum.a, 0.0);
}

// Moves a color towards one that is inside of a box, until it is inside too
float3 ClipToBox(float3 color, float3 inside, float3 smallest, float3 largest)
{
    // Gray pixels make the box flat, and rounding alone would put a color outside of it
    const float margin = 1e-5;
    const float3 difference = color - inside;
    const float3 room = select(difference > 0.0, largest - inside, inside - smallest) + margin;
    const float3 shares = room / max(abs(difference), margin);
    return inside + difference * saturate(min(shares.x, min(shares.y, shares.z)));
}

// What something else covered in the last image has the wrong color in the history. It is limited to the colors that are
// around the pixel now, so that it does not leave a trail. It moves towards their average and not the middle of the box,
// which can be a color with more than all the light there is.
float3 RectifyHistory(float3 history, int2 pixel, int2 last_pixel)
{
    float3 smallest = LoadColor(pixel);
    float3 largest = smallest;
    float3 sum = 0.0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            const float3 neighbor = LoadColor(clamp(pixel + int2(x, y), 0, last_pixel));
            smallest = min(smallest, neighbor);
            largest = max(largest, neighbor);
            sum += neighbor;
        }
    }
    return ClipToBox(history, sum / 9.0, smallest, largest);
}

// How much of the new image is used. There is more of it where something moves, since that makes the history blurry.
float GetNewShare(float2 motion_in_pixels)
{
    const float share_without_motion = 0.05;
    const float share_in_motion = 0.2;
    const float fast_motion = 10.0;
    return lerp(share_without_motion, share_in_motion, saturate(length(motion_in_pixels) / fast_motion));
}

// Particles move, but have no motion that the history could follow. A fast one is in a pixel for a single image, and would
// hardly be seen if most of the pixel came from the last images.
float LoadParticleShare(int2 pixel)
{
    return constants.particle_share_texture != no_texture ? lgx::textures_2d[constants.particle_share_texture].Load(int3(pixel, 0)).r : 0.0;
}

// The alpha is the number of images that the pixel is made of
float4 PS(FullscreenVertex input) : SV_Target0
{
    const int2 pixel = int2(input.position.xy);
    int2 size;
    lgx::textures_2d[constants.light_texture].GetDimensions(size.x, size.y);

    const float3 color = LoadColor(pixel);
    const float2 motion = GetMotionAround(pixel, size - 1);
    const float2 history_position = input.position.xy / size + motion;
    const bool was_outside = any(history_position != saturate(history_position));
    if (constants.has_history == 0 || was_outside)
    {
        return float4(Decompress(RgbFromYCoCg(color)), 1.0);
    }

    const float3 history = RectifyHistory(YCoCgFromRgb(Compress(SampleHistory(history_position, size))), pixel, size - 1);

    // The first images all count the same. With the usual share, a pixel would show the first of them for a long time.
    const float most_images = 64.0;
    const float image_count = min(lgx::textures_2d[constants.history_texture].SampleLevel(lgx::samplers[lgx::point_clamp], history_position, 0.0).a + 1.0, most_images);
    const float particle_share = LoadParticleShare(pixel);
    const float new_share = max(max(GetNewShare(motion * size), 1.0 / image_count), particle_share);
    const float remaining_images = min(image_count, 1.0 / max(particle_share, 1.0 / most_images));
    return float4(Decompress(RgbFromYCoCg(lerp(history, color, new_share))), remaining_images);
}

#ifndef LUTRA_3D_SCREEN_REFLECTION_HLSLI
#define LUTRA_3D_SCREEN_REFLECTION_HLSLI
#include "Fog.hlsli"
#include "LitSurface.hlsli"

// Follows reflections across the image, to find what they show of it. That can not be what is outside of the image or
// behind something.

// Rougher surfaces reflect light from so many directions that the sky and what is near them are enough
static const float roughness_without_reflections = 0.5;

struct ReflectedImage
{
    // Its mips get blurrier
    uint light_texture;
    uint depth_texture;
    uint normal_texture;

    // How far away something can be to be reflected
    float distance;

    // Of the water, relative to the camera. The image shows what is below it as if there was none.
    float lowest_height;
};

struct Reflection
{
    float3 light;

    // How much of what the surface reflects this is, which is zero if nothing was found
    float share;
};

// The position is from 0 to 1 across the image. The depth is the near plane divided by the distance along the view, which
// changes evenly along a line in the image.
struct ImagePoint
{
    float2 position;
    float depth;
};

ImagePoint GetImagePoint(View view, float3 relative_position)
{
    const float4 clip_position = mul(view.clip_from_relative, float4(relative_position, 1.0));
    ImagePoint image_point;
    image_point.position = 0.5 + 0.5 * clip_position.xy / clip_position.w;
    image_point.depth = clip_position.z / clip_position.w;
    return image_point;
}

ImagePoint Interpolate(ImagePoint start, ImagePoint end, float share)
{
    ImagePoint image_point;
    image_point.position = lerp(start.position, end.position, share);
    image_point.depth = lerp(start.depth, end.depth, share);
    return image_point;
}

// How far along a way something gets before it is outside of the image, as a share of it
float GetShareInImage(float2 start, float2 way)
{
    const float2 room = select(way > 0.0, 1.0 - start, start);
    const float2 shares = room / max(abs(way), 1e-6);
    return saturate(min(shares.x, shares.y));
}

int2 GetPixel(float2 position, float2 image_size)
{
    return clamp(int2(position * image_size), 0, int2(image_size) - 1);
}

float LoadImageDepth(ReflectedImage image, float2 image_size, float2 position)
{
    return lgx::textures_2d[image.depth_texture].Load(int3(GetPixel(position, image_size), 0)).r;
}

// Returns false if the way does not lead to anything. The offset is from 0 to 1, for where the steps are.
bool FindHit(ReflectedImage image, float2 image_size, ImagePoint start, ImagePoint end, float step_offset, out ImagePoint hit)
{
    hit = start;
    const uint most_steps = 48;
    const float length_in_pixels = length((end.position - start.position) * image_size);
    const uint step_count = min(uint(length_in_pixels), most_steps);
    ImagePoint last = start;
    bool was_in_front = true;
    for (uint i = 0; i < step_count; i++)
    {
        // The steps get longer, since what is close to the surface has to be exact to touch its reflection
        const float even_share = (i + 1.0 + step_offset) / (step_count + 1.0);
        const ImagePoint next = Interpolate(start, end, 0.5 * even_share * (1.0 + even_share));
        const bool is_in_front = next.depth >= LoadImageDepth(image, image_size, next.position);
        if (is_in_front || !was_in_front)
        {
            last = next;
            was_in_front = is_in_front;
            continue;
        }

        ImagePoint in_front = last;
        hit = next;
        for (uint j = 0; j < 5; j++)
        {
            const ImagePoint middle = Interpolate(in_front, hit, 0.5);
            if (middle.depth < LoadImageDepth(image, image_size, middle.position))
            {
                hit = middle;
            }
            else
            {
                in_front = middle;
            }
        }

        // It goes past behind something that is much nearer to the camera. The depth does not say how thick things are, so this
        // is a share of how far away they are.
        const float thickness = 0.02;
        if (hit.depth * (1.0 + thickness) > LoadImageDepth(image, image_size, hit.position))
        {
            return true;
        }
        last = next;
        was_in_front = false;
    }
    return false;
}

// Reflections end at the edges of the image, which would be seen without this
float GetShareAtEdge(float2 position)
{
    const float width_of_fading = 0.1;
    const float2 distance_to_edge = min(position, 1.0 - position);
    return smoothstep(0.0, width_of_fading, min(distance_to_edge.x, distance_to_edge.y));
}

// How far the directions of a reflection are spread. The slopes of the surface have half of this standard deviation for a GGX
// distribution, without the few that are very steep.
float GetReflectionDeviation(float roughness)
{
    return sqrt(2.0) * roughness * roughness;
}

// The average light around a hit that a rough surface reflects to a pixel
float3 SampleBlurredLight(ReflectedImage image, LightingParameters lighting, float2 image_size, float2 position, float deviation, float distance_from_camera)
{
    const float pixels_per_unit = 0.5 * image_size.y / (length(lighting.ray_down) * distance_from_camera);

    // The standard deviation of what goes into a sample, in texels
    const float sample_deviation = 0.9;
    const float mip = log2(max(deviation * pixels_per_unit / sample_deviation, 1.0));

    // Texels of the blurry mips are large, and would be seen with fewer samples
    const float2 offset = 0.5 * (exp2(mip) - 1.0) / image_size;
    float3 sum = 0.0;
    for (int y = -1; y <= 1; y += 2)
    {
        for (int x = -1; x <= 1; x += 2)
        {
            sum += lgx::textures_2d[image.light_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], position + float2(x, y) * offset, mip).rgb;
        }
    }
    return 0.25 * sum;
}

// From 0 to 1, and different in every pixel of four by four, which turns the edges between the steps into fine noise. With
// another shift in each image, temporal antialiasing removes that too.
float GetPattern(uint2 pixel, float shift)
{
    static const uint pattern[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    return frac((pattern[4 * (pixel.y & 3) + (pixel.x & 3)] + 0.5) / 16.0 + shift);
}

// Follows one direction of the reflection, and blurs what is there by the deviation. The step offset is from GetPattern.
Reflection FindReflection(View view, LightingParameters lighting, ReflectedImage image, Surface surface, float3 relative_position, float3 direction, float deviation, float step_offset)
{
    Reflection reflection;
    reflection.light = 0.0;
    reflection.share = 0.0;
    if (surface.roughness >= roughness_without_reflections)
    {
        return reflection;
    }

    float2 image_size;
    lgx::textures_2d[image.depth_texture].GetDimensions(image_size.x, image_size.y);

    // Starts a bit above the surface, which would otherwise reflect itself because of rounding
    const float share_of_distance = 1e-3;
    const float3 start_position = relative_position + share_of_distance * length(relative_position) * surface.normal;
    const float3 forward = normalize(cross(lighting.ray_right, lighting.ray_down));
    const float start_distance = dot(start_position, forward);
    const float speed_towards_camera = -dot(direction, forward);
    const float distance_to_near_plane = 0.99 * (start_distance - lighting.near_plane) / max(speed_towards_camera, 1e-6);
    float distance = speed_towards_camera > 0.0 ? min(image.distance, distance_to_near_plane) : image.distance;
    if (direction.y < 0.0 && start_position.y > image.lowest_height)
    {
        distance = min(distance, (image.lowest_height - start_position.y) / direction.y);
    }

    const ImagePoint start = GetImagePoint(view, start_position);
    ImagePoint end = GetImagePoint(view, start_position + distance * direction);
    end = Interpolate(start, end, GetShareInImage(start.position, end.position - start.position));

    ImagePoint hit;
    if (!FindHit(image, image_size, start, end, step_offset, hit))
    {
        return reflection;
    }

    const float3 normal = DecodeOctahedral(lgx::textures_2d[image.normal_texture].Load(int3(GetPixel(hit.position, image_size), 0)).xy);
    const float3 hit_position = GetRay(lighting, 2.0 * hit.position - 1.0) * (lighting.near_plane / hit.depth);
    const float hit_distance = length(hit_position - start_position);

    // The other side of something is not in the image. What is seen instead fades out before the reflection gets there.
    const float facing_share = saturate(-4.0 * dot(normal, direction));

    // Of what is towards the camera, only narrow parts at the edges face the surface and are in the image too
    const float towards_camera_share = 1.0 - smoothstep(0.2, 0.7, dot(direction, -normalize(relative_position)));
    const float distance_share = 1.0 - pow(saturate(hit_distance / image.distance), 4.0);
    const float smooth_share = 1.0 - smoothstep(0.6 * roughness_without_reflections, roughness_without_reflections, surface.roughness);
    reflection.share = facing_share * towards_camera_share * distance_share * smooth_share * GetShareAtEdge(hit.position);

    const float3 light = SampleBlurredLight(image, lighting, image_size, hit.position, deviation * hit_distance, length(hit_position));
    reflection.light = AddFogOnTheWay(lighting, light, start_position, direction, hit_distance);
    return reflection;
}

#endif

#include "FiniteLight.hlsli"
#include "LitSurface.hlsli"
#include "Motion.hlsli"
#include "PushConstants.h"
#include "ScreenReflection.hlsli"
#include "SurfaceLighting.hlsli"
#include "Waves.hlsli"

// Draws the surface of the water over what is behind it. Some of the light is reflected, and the rest comes from below: from
// what is there, and from the water itself.

[[vk::push_constant]]
WaterConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<WaterParameters> water_buffers[];

static const float refractive_index = 1.33;
static const float reflectance = 0.02;

// Of the angle between straight down and most of the skylight, once it is in the water
static const float cosine_of_skylight = 0.83;

struct Varyings
{
    float4 position : SV_Position;
    float3 relative_position : TEXCOORD0;
    float2 position_without_waves : TEXCOORD1;
};

struct WaterPixel
{
    float4 light : SV_Target0;
    float2 motion : SV_Target1;
};

// The squares between the rings are about as wide as they are far from the camera, times this
static const float angle_of_segment = 2.0 * pi / (water_sector_count * water_segments_per_sector);

float GetRadius(uint ring, float camera_height)
{
    const bool is_horizon = ring == water_ring_count;
    const float radius = camera_height * sinh((is_horizon ? ring - 1 : ring) * angle_of_segment);
    return is_horizon ? 1000.0 * radius : radius;
}

Varyings VS(uint vertex_id : SV_VertexID, uint sector : SV_InstanceID)
{
    const View view = view_buffers[constants.view_buffer][camera_view];
    const WaterParameters water = water_buffers[constants.water_buffer][0];

    const uint vertices_per_ring = water_segments_per_sector + 1;
    const uint segment = sector * water_segments_per_sector + vertex_id % vertices_per_ring;
    const float smallest_camera_height = 0.5;
    const float camera_height = max(abs(water.height_from_camera), smallest_camera_height);
    const float radius = GetRadius(vertex_id / vertices_per_ring, camera_height);
    const float2 position = radius * float2(cos(segment * angle_of_segment), sin(segment * angle_of_segment));
    const float distance_between_vertices = angle_of_segment * length(float2(radius, camera_height));

    const float3 without_waves = float3(position.x, water.height_from_camera, position.y);
    const bool has_waves = water.sideways_share > 0.0;
    const float3 offset = has_waves ? GetWaveOffset(constants.wave_tile_buffer, water.sideways_share, position, distance_between_vertices) : 0.0;

    Varyings output;
    output.relative_position = without_waves + offset;
    output.position_without_waves = position;
    output.position = mul(view.clip_from_relative, float4(output.relative_position, 1.0));
    return output;
}

WaveSurface GetSurfaceWithWaves(WaterParameters water, float2 position)
{
    if (water.sideways_share == 0.0)
    {
        WaveSurface flat;
        flat.normal = float3(0.0, 1.0, 0.0);
        flat.slope_variance = 0.0;
        return flat;
    }
    return GetWaveSurface(constants.wave_tile_buffer, water.sideways_share, position);
}

// How much light from everywhere around is reflected to the viewer by waves of which some hide each other, from "Real-time
// Realistic Ocean Lighting using Seamless Transitions from Geometry to BRDF" by Bruneton, Neyret and Holzschuch
float GetReflectedShare(float slope_variance, float cosine_of_viewer)
{
    const float slope_along_view = sqrt(0.5 * slope_variance);
    const float at_low_angles = pow(1.0 - cosine_of_viewer, 5.0 * exp(-2.69 * slope_along_view)) / (1.0 + 22.7 * pow(slope_along_view, 1.5));
    return reflectance + (1.0 - reflectance) * at_low_angles;
}

Surface GetWaterSurface(float slope_variance, float3 normal, float3 to_viewer)
{
    // Short waves are only in the normal, so it can point away from the viewer where the surface itself does not
    const float smallest_cosine = 0.02;
    const float missing_cosine = max(smallest_cosine - dot(normal, to_viewer), 0.0);

    Surface surface;
    surface.normal = normalize(normal + missing_cosine * to_viewer);
    surface.base_color = 0.0;
    surface.metallic = 0.0;
    surface.roughness = min(pow(slope_variance, 0.25), 1.0);
    surface.dielectric_reflectance = reflectance;
    surface.occlusion = 1.0;
    surface.opacity = 0.0;
    return surface;
}

// Relative to the camera, and very far away where there is only sky
float3 LoadPositionBehind(LightingParameters lighting, int2 pixel, float2 image_size)
{
    const float smallest_depth = 1e-6;
    const float depth = lgx::textures_2d[constants.depth_behind_texture].Load(int3(pixel, 0)).r;
    return GetRay(lighting, 2.0 * (pixel + 0.5) / image_size - 1.0) * (lighting.near_plane / max(depth, smallest_depth));
}

// Close to the edges of the image it stays inside of them, since there is nothing to read outside
float2 LimitToImage(float2 position, float2 offset)
{
    const float2 room = max(select(offset > 0.0, 1.0 - position, position), 1e-4);
    return position + room * tanh(offset / room);
}

struct Background
{
    int2 pixel;
    float3 relative_position;

    // Whether it is seen through the water, and not in front of it or above it
    bool is_below;
};

// What the image shows at a position in the water
Background LoadBackground(LightingParameters lighting, float2 image_size, float2 pixel_position, float3 surface_position, float3 position)
{
    const float4 clip_position = mul(view_buffers[constants.view_buffer][camera_view].clip_from_relative, float4(position, 1.0));
    const float2 straight = pixel_position / image_size;
    const float2 bent = 0.5 + 0.5 * clip_position.xy / clip_position.w;

    Background background;
    background.pixel = min(int2(LimitToImage(straight, bent - straight) * image_size), int2(image_size) - 1);
    background.relative_position = LoadPositionBehind(lighting, background.pixel, image_size);
    const bool is_in_view = clip_position.w > 0.0;
    const bool is_behind = dot(background.relative_position, background.relative_position) > dot(surface_position, surface_position);
    background.is_below = is_in_view && is_behind && background.relative_position.y < surface_position.y;
    return background;
}

float Square(float value)
{
    return value * value;
}

// A bank that falls away from the camera hides where the light gets to it, which looks like the edge of what is seen of the
// bank. That is somewhere between these shares of the way. Without a bank it is the same background as before.
Background FindBank(LightingParameters lighting, float2 image_size, float2 pixel_position, float3 surface_position, float3 way, float visible_share, float hidden_share, Background background)
{
    // Often only a little of the bank is seen below the surface
    const uint halving_count = 6;
    for (uint i = 0; i < halving_count; i++)
    {
        const float share = 0.5 * (visible_share + hidden_share);
        const float3 position = surface_position + share * way;
        const Background candidate = LoadBackground(lighting, image_size, pixel_position, surface_position, position);
        const bool is_visible = candidate.is_below && length(candidate.relative_position) > length(position);
        if (is_visible)
        {
            visible_share = share;
            continue;
        }

        hidden_share = share;
        if (candidate.is_below)
        {
            background = candidate;
            background.relative_position = position;
        }
    }
    return background;
}

// Follows the light through the water to the first thing in the image that is in its way
Background FindBackground(LightingParameters lighting, WaterParameters water, float2 pixel_position, float3 surface_position, float3 direction)
{
    float2 image_size;
    lgx::textures_2d[constants.depth_behind_texture].GetDimensions(image_size.x, image_size.y);

    Background background;
    background.pixel = int2(pixel_position);
    background.relative_position = LoadPositionBehind(lighting, background.pixel, image_size);
    background.is_below = true;
    const float straight_distance_in_front = length(background.relative_position) - length(surface_position);

    // Going as deep as what is straight behind the surface ends exactly at a flat ground. What is there can be deeper, but
    // hardly any light gets through more water than the limit.
    const float3 depth_per_length = direction / max(-direction.y, 0.1);
    const float smallest_extinction = 1e-3;
    const float3 extinction = water.absorption + water.scattering;
    const float deepest = 5.0 / max(min(extinction.r, min(extinction.g, extinction.b)), smallest_extinction);
    float water_depth = clamp(surface_position.y - background.relative_position.y, 0.0, deepest);
    const Background below = LoadBackground(lighting, image_size, pixel_position, surface_position, surface_position + water_depth * depth_per_length);
    if (below.is_below)
    {
        background = below;
        water_depth = clamp(surface_position.y - below.relative_position.y, water_depth, deepest);
    }

    // The last step is a little further than that, so that the light gets to what is there. The first ones are short, to find
    // the ground of the shore.
    const uint step_count = 12;
    const float3 way = 1.05 * water_depth * depth_per_length;
    bool is_hidden = false;
    float hidden_share = 0.0;
    float last_share = 0.0;
    float last_distance_in_front = straight_distance_in_front;
    for (uint i = 1; i <= step_count; i++)
    {
        const float share = Square(float(i) / step_count);
        const float3 position = surface_position + share * way;
        const Background candidate = LoadBackground(lighting, image_size, pixel_position, surface_position, position);
        const float distance_in_front = length(candidate.relative_position) - length(position);

        // The light can go past behind something that is much nearer to the camera
        const float step_length = (share - Square(float(i - 1) / step_count)) * length(way);
        const bool is_visible = candidate.is_below && distance_in_front > -2.0 * step_length;
        if (!is_visible)
        {
            if (!is_hidden)
            {
                is_hidden = true;
                hidden_share = share;
            }
            continue;
        }
        is_hidden = false;
        if (distance_in_front <= 0.0)
        {
            const float share_of_step = last_distance_in_front / max(last_distance_in_front - distance_in_front, 1e-6);
            const float3 end = surface_position + lerp(last_share, share, share_of_step) * way;
            const Background at_end = LoadBackground(lighting, image_size, pixel_position, surface_position, end);
            background = candidate;
            if (at_end.is_below)
            {
                background = at_end;
            }

            // What is there can be the edge of a bank, and the light then comes from deeper than that
            background.relative_position = end;
            return background;
        }
        background = candidate;
        last_share = share;
        last_distance_in_front = distance_in_front;
    }
    if (!is_hidden)
    {
        return background;
    }

    // It never came out again, so what hides it goes on until there
    return FindBank(lighting, image_size, pixel_position, surface_position, way, last_share, hidden_share, background);
}

// What the water sends to the viewer of a light from above, up to a distance along the way that is seen. The illuminance is
// that of the surface, and the cosines are of the angles to straight down in the water.
float3 ScatterLight(WaterParameters water, float3 illuminance, float cosine_of_light, float cosine_of_view, float distance)
{
    const float smallest_loss = 1e-5;
    const float3 loss = max(water.absorption + water.scattering, smallest_loss) * (1.0 + cosine_of_view / cosine_of_light);
    const float3 scattered = water.scattering / (4.0 * pi) * illuminance / cosine_of_light;
    return scattered * (1.0 - exp(-loss * distance)) / loss;
}

float3 GetLightFromBelow(LightingParameters lighting, WaterParameters water, Surface surface, float2 pixel_position, float3 surface_position, float3 to_viewer, float sun_visibility)
{
    const float3 direction = refract(-to_viewer, surface.normal, 1.0 / refractive_index);
    const Background background = FindBackground(lighting, water, pixel_position, surface_position, direction);
    const float distance = length(background.relative_position - surface_position);
    const float cosine_of_view = max(-direction.y, 0.0);

    // What is below the water was lit as if there was none, so this includes the way of the light down to it
    const float water_depth = max(surface_position.y - background.relative_position.y, 0.0);
    const float3 transmittance = exp(-(water.absorption + water.scattering) * (distance + water_depth / cosine_of_skylight));

    const float3 up = float3(0.0, 1.0, 0.0);
    float3 light = transmittance * lgx::textures_2d[constants.light_behind_texture].Load(int3(background.pixel, 0)).rgb;
    light += ScatterLight(water, pi * GetDiffuseSkylight(lighting, up), cosine_of_skylight, cosine_of_view, distance);

    const float cosine_of_sun = lighting.direction_to_sun.y;
    if (cosine_of_sun > 0.0)
    {
        const float entering_share = (1.0 - reflectance) * (1.0 - pow(1.0 - cosine_of_sun, 5.0));
        const float cosine_in_water = sqrt(1.0 - (1.0 - cosine_of_sun * cosine_of_sun) / (refractive_index * refractive_index));
        const float3 illuminance = sun_visibility * entering_share * cosine_of_sun * lighting.sun_illuminance;
        light += ScatterLight(water, illuminance, cosine_in_water, cosine_of_view, distance);
    }
    return light;
}

// From the sky and from what is above the water
float3 GetReflectedLight(View view, LightingParameters lighting, Surface surface, float4 pixel_position, float3 relative_position, float3 to_viewer)
{
    const float3 direction = GetMainReflection(surface, to_viewer);
    const float3 skylight = GetBlurredSkyInFog(lighting, relative_position, direction, surface.roughness);
    const bool goes_into_water = direction.y <= 0.0;
    if (constants.blurred_light_texture == no_texture || goes_into_water)
    {
        return skylight;
    }

    // The waves are not blended with the last images, so nothing changes between them
    const float step_offset = GetPattern(uint2(pixel_position.xy), 0.0);
    ReflectedImage image;
    image.light_texture = constants.blurred_light_texture;
    image.depth_texture = constants.depth_behind_texture;
    image.normal_texture = constants.normal_texture;
    image.distance = constants.reflection_distance;
    image.lowest_height = water_buffers[constants.water_buffer][0].height_from_camera;
    const Reflection reflection = FindReflection(view, lighting, image, surface, relative_position, direction, GetReflectionDeviation(surface.roughness), step_offset);
    return lerp(skylight, reflection.light, reflection.share);
}

float2 GetMotionOfSurface(WaterParameters water, float2 position_without_waves, float3 relative_position)
{
    // Every wave has another speed, so what is seen of them is different in each image. Far away none are seen, and the
    // horizon would flicker without the last images.
    const float largest_turn_of_seen_wave = 3.0;
    const float turn_in_a_pixel = water.longest_moving_wave_number * length(float4(ddx(position_without_waves), ddy(position_without_waves)));
    if (water.longest_moving_wave_number > 0.0 && turn_in_a_pixel < largest_turn_of_seen_wave)
    {
        return motion_from_outside_of_the_image;
    }
    const View view = view_buffers[constants.view_buffer][camera_view];
    const View previous_view = view_buffers[constants.view_buffer][previous_camera_view];
    const float3 previous_relative_position = relative_position + (view.camera_position - previous_view.camera_position);
    return GetMotion(
        mul(view.clip_from_relative, float4(relative_position, 1.0)).xyw,
        mul(previous_view.clip_from_relative, float4(previous_relative_position, 1.0)).xyw);
}

WaterPixel PS(Varyings input)
{
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const WaterParameters water = water_buffers[constants.water_buffer][0];

    // Images that are not blended would shake. At the horizon the surface goes so far within a pixel that this would move it
    // to somewhere else.
    const float largest_share_of_distance = 0.2;
    const bool is_near_horizon = length(fwidth(input.relative_position)) > largest_share_of_distance * length(input.relative_position);
    if (water.longest_moving_wave_number > 0.0 && !is_near_horizon)
    {
        input.relative_position += water.jitter.x * ddx(input.relative_position) + water.jitter.y * ddy(input.relative_position);
        input.position_without_waves += water.jitter.x * ddx(input.position_without_waves) + water.jitter.y * ddy(input.position_without_waves);
    }

    const float3 to_viewer = -normalize(input.relative_position);
    const WaveSurface waves = GetSurfaceWithWaves(water, input.position_without_waves);
    const float slope_variance = waves.slope_variance + water.unseen_slope_variance;
    const Surface surface = GetWaterSurface(slope_variance, waves.normal, to_viewer);

    const float3 up = float3(0.0, 1.0, 0.0);
    const float sun_visibility = GetSunVisibility(constants.view_buffer, lighting, input.relative_position, up);
    const View view = view_buffers[constants.view_buffer][camera_view];
    float3 light = sun_visibility * ReflectDirectionalLight(surface, to_viewer, lighting.direction_to_sun, lighting.sun_illuminance);
    light += ReflectLocalLights(lighting, constants.light_buffer, constants.light_count, surface, view.camera_position, input.relative_position, to_viewer);

    const float reflected_share = GetReflectedShare(slope_variance, saturate(dot(surface.normal, to_viewer)));
    light += reflected_share * GetReflectedLight(view, lighting, surface, input.position, input.relative_position, to_viewer);
    light += (1.0 - reflected_share) * GetLightFromBelow(lighting, water, surface, input.position.xy, input.relative_position, to_viewer, sun_visibility);

    WaterPixel output;
    output.light = float4(MakeFinite(light), 1.0);
    output.motion = GetMotionOfSurface(water, input.position_without_waves, input.relative_position);
    return output;
}

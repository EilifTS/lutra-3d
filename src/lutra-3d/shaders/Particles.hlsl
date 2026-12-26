#include "FiniteLight.hlsli"
#include "LitSurface.hlsli"
#include "PushConstants.h"
#include "SurfaceLighting.hlsli"

// Draws squares that face the camera. Many of them can be in front of each other, so everything about their light is worked
// out at the corners.

[[vk::push_constant]]
ParticleConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<Particle> particle_buffers[];

struct Varyings
{
    float4 position : SV_Position;

    // From the top left of the texture
    float2 coordinates : TEXCOORD0;

    // Of the particle, which the colors of the texture are multiplied with, and of the fog in front of it
    float3 light : TEXCOORD1;
    float3 fog_light : TEXCOORD2;
    nointerpolation uint particle_index : TEXCOORD3;
};

struct Axes
{
    float3 right;
    float3 up;
};

Axes GetAxes(LightingParameters lighting, Particle particle, float3 to_viewer)
{
    const float3 seen_stretch = particle.stretch - dot(particle.stretch, to_viewer) * to_viewer;
    const float seen_length = length(seen_stretch);
    Axes axes;
    if (seen_length > 1e-3 * particle.size)
    {
        axes.up = seen_stretch / seen_length;
        axes.right = cross(axes.up, to_viewer);
        return axes;
    }

    const float3 right = normalize(cross(to_viewer, lighting.ray_down));
    const float3 up = cross(to_viewer, right);
    float sine;
    float cosine;
    sincos(particle.turn, sine, cosine);
    axes.right = cosine * right + sine * up;
    axes.up = cosine * up - sine * right;
    return axes;
}

// A cloud sends light in all directions, but more of it from the side that is lit. This adds up to all of the light over
// all directions, as for a ball that is cut into slices.
float GetScatteredShare(float3 normal, float3 to_light)
{
    return (1.0 + dot(normal, to_light)) / (4.0 * pi);
}

float3 GetLampLight(LightingParameters lighting, Particle particle, float3 camera_position, float3 relative_position, float3 normal)
{
    float3 lamp_light = 0.0;
    for (uint i = 0; i < constants.light_count; i++)
    {
        const LocalLight light = light_buffers[constants.light_buffer][i];
        const float3 position_from_light = relative_position - (light.position - camera_position);

        // Most of a particle is not as near as its middle can be, for example in a fire with a lamp in it
        const float distance = max(length(position_from_light), 1e-6);
        const float3 position_of_most = position_from_light * max(1.0, 0.5 * particle.size / distance);
        float3 direction_from_light;
        const float3 illuminance = GetLocalLight(light, position_of_most, direction_from_light);
        if (any(illuminance > 0.0))
        {
            const float visibility = GetLocalLightVisibility(lighting, light, i, position_from_light, -direction_from_light);
            lamp_light += visibility * GetScatteredShare(normal, -direction_from_light) * illuminance;
        }
    }
    return lamp_light;
}

float3 GetReflectedLight(LightingParameters lighting, Particle particle, float3 camera_position, float3 relative_position, float3 normal)
{
    const float3 reflected_share = particle.opacity * particle.color;
    if (all(reflected_share == 0.0))
    {
        return 0.0;
    }

    const float sun_visibility = any(lighting.sun_illuminance > 0.0) ? GetSunVisibility(constants.view_buffer, lighting, relative_position, lighting.direction_to_sun) : 0.0;
    float3 light = GetDiffuseSkylight(lighting, normal);
    light += sun_visibility * GetScatteredShare(normal, lighting.direction_to_sun) * lighting.sun_illuminance;
    light += GetLampLight(lighting, particle, camera_position, relative_position, normal);
    return reflected_share * light;
}

Varyings VS(uint vertex_id : SV_VertexID)
{
    const uint particle_index = vertex_id / particle_corner_count;
    const uint corner_index = vertex_id % particle_corner_count;
    const Particle particle = particle_buffers[constants.particle_buffer][particle_index];
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const View view = view_buffers[constants.view_buffer][camera_view];

    const float3 middle = particle.position - view.camera_position;
    const float distance = length(middle);
    const float3 to_viewer = distance > 0.0 ? -middle / distance : -normalize(lighting.ray_forward);
    const Axes axes = GetAxes(lighting, particle, to_viewer);

    const float2 corner = float2((corner_index & 1) != 0 ? 1.0 : -1.0, (corner_index & 2) != 0 ? 1.0 : -1.0);
    const float3 to_corner = 0.5 * (particle.size * (corner.x * axes.right + corner.y * axes.up) + corner.y * particle.stretch);
    const float3 relative_position = middle + to_corner;

    // The corners themselves can be below the ground, where it is dark, while hardly anything of the particle is
    const float3 lit_position = middle + 0.5 * to_corner;
    const float3 normal = normalize(corner.x * axes.right + corner.y * axes.up + to_viewer);
    const float3 light = GetReflectedLight(lighting, particle, view.camera_position, lit_position, normal) + particle.emissive;

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
    output.coordinates = float2(0.5 + 0.5 * corner.x, 0.5 - 0.5 * corner.y);
    output.light = MakeFinite(AddFog(lighting, light, 0.0, relative_position));
    output.fog_light = AddFog(lighting, 0.0, particle.opacity, relative_position);
    output.particle_index = particle_index;
    return output;
}

float4 SampleFrame(Particle particle, uint frame, float2 coordinates, float2 texture_size, float mip)
{
    // Nearer to its edges the sampler would mix it with the frames that are next to it
    const float2 frame_count = float2(particle.columns, particle.rows);
    const float2 half_texel = min(0.5 * exp2(ceil(mip)) * frame_count / texture_size, 0.5);
    const float2 inside = clamp(coordinates, half_texel, 1.0 - half_texel);
    const float2 corner = float2(frame % particle.columns, frame / particle.columns);
    return lgx::textures_2d[NonUniformResourceIndex(particle.texture_index)].SampleLevel(lgx::samplers[lgx::linear_clamp], (corner + inside) / frame_count, mip);
}

// The alpha is the shape of the particle
float4 SampleShape(Particle particle, float2 coordinates)
{
    if (particle.texture_index == no_texture)
    {
        const float2 from_middle = 2.0 * coordinates - 1.0;
        const float inside = saturate(1.0 - dot(from_middle, from_middle));
        return float4(1.0, 1.0, 1.0, inside * inside);
    }

    const Texture2D shape = lgx::textures_2d[NonUniformResourceIndex(particle.texture_index)];
    float2 texture_size;
    shape.GetDimensions(texture_size.x, texture_size.y);
    const float mip = shape.CalculateLevelOfDetail(lgx::samplers[lgx::linear_clamp], coordinates / float2(particle.columns, particle.rows));

    const uint last_frame = particle.columns * particle.rows - 1;
    const float frame = clamp(particle.frame, 0.0, last_frame);
    const uint first = uint(frame);
    const float4 first_shape = SampleFrame(particle, first, coordinates, texture_size, mip);
    const float4 next_shape = SampleFrame(particle, min(first + 1, last_frame), coordinates, texture_size, mip);
    return lerp(first_shape, next_shape, frac(frame));
}

// Less than one close to the camera and to what is behind the particle
float GetFade(LightingParameters lighting, Particle particle, float4 position)
{
    if (particle.softness == 0.0)
    {
        return 1.0;
    }

    const float distance = lighting.near_plane / position.z;
    const float depth_behind = lgx::textures_2d[constants.depth_texture].Load(int3(position.xy, 0)).r;
    const float distance_behind = lighting.near_plane / max(depth_behind, 1e-20);
    const float room = min(distance - lighting.near_plane, distance_behind - distance);
    return saturate(room / (particle.softness * particle.size));
}

struct ParticlePixel
{
    float4 light : SV_Target0;

    // How much of what is seen are particles, whose motion is not known to the antialiasing
    float4 particle_share : SV_Target1;
};

ParticlePixel PS(Varyings input)
{
    const Particle particle = particle_buffers[constants.particle_buffer][input.particle_index];
    const LightingParameters lighting = lighting_buffers[constants.lighting_buffer][0];
    const float4 shape = SampleShape(particle, input.coordinates);
    const float alpha = shape.a * GetFade(lighting, particle, input.position);
    const float coverage = alpha * particle.opacity;
    const float3 light = alpha * (shape.rgb * input.light + input.fog_light);

    const float3 own_light = constants.exposure * alpha * shape.rgb * particle.emissive;
    const float brightness = max(own_light.r, max(own_light.g, own_light.b));

    ParticlePixel output;
    output.light = float4(MakeFinite(light), coverage);
    output.particle_share = float4(max(coverage, brightness / (1.0 + brightness)), 0.0, 0.0, coverage);
    return output;
}

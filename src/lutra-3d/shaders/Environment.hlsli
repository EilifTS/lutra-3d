#ifndef LUTRA_3D_ENVIRONMENT_HLSLI
#define LUTRA_3D_ENVIRONMENT_HLSLI
#include "Brdf.hlsli"
#include "Octahedral.hlsli"
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

bool HasEnvironment(Environment environment)
{
    return environment.panorama_texture != no_texture;
}

// The panorama has negative z in the middle, positive x to the right of it, and up at the top. Its left and right edges
// are next to each other, which the sampler takes care of.
float2 GetPanoramaCoordinates(float3 direction)
{
    const bool is_straight_up_or_down = all(direction.xz == 0.0);
    const float turn = is_straight_up_or_down ? 0.0 : atan2(direction.x, -direction.z);
    const float angle_from_top = acos(clamp(direction.y, -1.0, 1.0));
    return float2(0.5 + turn / (2.0 * pi), angle_from_top / pi);
}

// The opposite of GetPanoramaCoordinates
float3 GetPanoramaDirection(float2 coordinates)
{
    const float turn = 2.0 * pi * (coordinates.x - 0.5);
    const float angle_from_top = pi * coordinates.y;
    return float3(sin(angle_from_top) * sin(turn), cos(angle_from_top), -sin(angle_from_top) * cos(turn));
}

float3 SamplePanorama(uint panorama_texture, float3 direction, float mip)
{
    uint width;
    uint height;
    uint mip_count;
    lgx::textures_2d[panorama_texture].GetDimensions(0, width, height, mip_count);

    // Closer to the top and bottom than half a texel, the sampler would mix them
    const float half_texel = 0.5 / max(height >> uint(ceil(mip)), 1);
    float2 coordinates = GetPanoramaCoordinates(direction);
    coordinates.y = clamp(coordinates.y, half_texel, 1.0 - half_texel);
    return lgx::textures_2d[panorama_texture].SampleLevel(lgx::samplers[lgx::linear_wrap], coordinates, mip).rgb;
}

// The mip where a texel is as large as something with this width, which is an angle
float GetPanoramaMip(uint panorama_texture, float angle)
{
    uint width;
    uint height;
    uint mip_count;
    lgx::textures_2d[panorama_texture].GetDimensions(0, width, height, mip_count);

    const float texel_angle = pi / height;
    return clamp(log2(angle / texel_angle), 0.0, mip_count - 1.0);
}

// The directions of the texels at the edges are exactly at the edges of the octahedron. Each is there twice with the same
// light, so that there is no seam between them.
float2 GetEnvironmentCoordinates(float3 direction, float size)
{
    const float2 from_first_to_last_texel = 0.5 + 0.5 * EncodeOctahedral(direction);
    return (from_first_to_last_texel * (size - 1.0) + 0.5) / size;
}

// The opposite of GetEnvironmentCoordinates
float3 GetEnvironmentDirection(uint2 texel, float size)
{
    return DecodeOctahedral(2.0 * texel / (size - 1.0) - 1.0);
}

uint GetReflectionsSize(uint mip, uint roughest_mip)
{
    return roughest_reflections_size << (roughest_mip - mip);
}

// Every mip has half as many texels as the one before it, and is for reflections that are twice as wide. The first one is
// for mirrors.
float GetReflectionsRoughness(uint mip, uint roughest_mip)
{
    return mip == 0 ? 0.0 : exp2(0.5 * (float(mip) - roughest_mip));
}

// The opposite of GetReflectionsRoughness, which is between two mips for most roughnesses. The width of a reflection is that
// of the roughness squared.
float GetReflectionsMip(float roughness, uint roughest_mip)
{
    const float second_width = pow(GetReflectionsRoughness(1, roughest_mip), 2.0);
    const float width = roughness * roughness;
    return width < second_width ? width / second_width : min(roughest_mip + log2(width), roughest_mip);
}

float3 SampleReflections(Environment environment, float3 direction, uint mip)
{
    const float2 coordinates = GetEnvironmentCoordinates(direction, GetReflectionsSize(mip, environment.roughest_mip));
    return lgx::textures_2d[environment.reflections_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates, mip).rgb;
}

float3 TurnToEnvironment(Environment environment, float3 direction)
{
    const float x = environment.cosine_of_turn * direction.x - environment.sine_of_turn * direction.z;
    const float z = environment.sine_of_turn * direction.x + environment.cosine_of_turn * direction.z;
    return float3(x, direction.y, z);
}

float3 GetEnvironmentColor(Environment environment, float3 direction, float pixel_angle)
{
    const float mip = GetPanoramaMip(environment.panorama_texture, pixel_angle);
    return environment.brightness * SamplePanorama(environment.panorama_texture, TurnToEnvironment(environment, direction), mip);
}

float3 GetBlurredEnvironment(Environment environment, float3 direction, float roughness)
{
    // A texel has another place in each mip, so the sampler can not blend them
    const float mip = GetReflectionsMip(roughness, environment.roughest_mip);
    const uint sharper_mip = uint(mip);
    const uint blurrier_mip = min(sharper_mip + 1, environment.roughest_mip);

    const float3 turned = TurnToEnvironment(environment, direction);
    const float3 sharper = SampleReflections(environment, turned, sharper_mip);
    const float3 blurrier = SampleReflections(environment, turned, blurrier_mip);
    return environment.brightness * lerp(sharper, blurrier, mip - sharper_mip);
}

float3 GetDiffuseEnvironment(Environment environment, float3 normal)
{
    const float2 coordinates = GetEnvironmentCoordinates(TurnToEnvironment(environment, normal), diffuse_environment_size);
    return environment.brightness * lgx::textures_2d[environment.diffuse_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates, 0.0).rgb;
}

#endif

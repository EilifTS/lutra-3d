#ifndef LUTRA_3D_SKY_HLSLI
#define LUTRA_3D_SKY_HLSLI
#include <lutra-gfx/Bindless.hlsli>

// The light from the sky is always a mix of its three colors, however it is blurred. So the mixes for every direction and
// roughness are in a texture that does not depend on the colors, which SkyWeights.hlsl fills.
struct Sky
{
    float3 zenith;
    float unused0;
    float3 horizon;
    float unused1;
    float3 ground;
    float unused2;
};

// How much of the light from a direction has the color of the zenith and of the ground. The rest is the horizon.
float2 GetSkyWeights(float height)
{
    const float end_of_haze = 0.1;
    const float zenith = 1.0 - pow(1.0 - saturate(height), 3.0);
    const float ground = smoothstep(0.0, end_of_haze, -height);
    return float2(zenith, ground);
}

float3 MixSkyColors(Sky sky, float2 weights)
{
    return sky.horizon + weights.x * (sky.zenith - sky.horizon) + weights.y * (sky.ground - sky.horizon);
}

float3 GetSkyColor(Sky sky, float3 direction)
{
    return MixSkyColors(sky, GetSkyWeights(direction.y));
}

static const uint2 sky_weights_size = uint2(64, 16);

// The texture has more texels for directions near the horizon, where the colors change the most
float2 GetSkyWeightsCoordinates(float height, float roughness)
{
    const float2 from_first_to_last_texel = float2(0.5 + 0.5 * sign(height) * sqrt(abs(height)), roughness);
    return (from_first_to_last_texel * (sky_weights_size - 1) + 0.5) / sky_weights_size;
}

// The opposite of GetSkyWeightsCoordinates
void GetHeightAndRoughness(uint2 texel, out float height, out float roughness)
{
    const float2 from_first_to_last_texel = float2(texel) / (sky_weights_size - 1);
    const float root = 2.0 * from_first_to_last_texel.x - 1.0;
    height = root * abs(root);
    roughness = from_first_to_last_texel.y;
}

// The average light from around a direction, as wide as the reflection in a surface with this roughness
float3 GetBlurredSky(Sky sky, uint sky_weights_texture, float3 direction, float roughness)
{
    const float2 coordinates = GetSkyWeightsCoordinates(clamp(direction.y, -1.0, 1.0), roughness);
    return MixSkyColors(sky, lgx::textures_2d[sky_weights_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates, 0.0).xy);
}

// The average light on a matte surface
float3 GetDiffuseSkylight(Sky sky, uint sky_weights_texture, float3 normal)
{
    const float2 coordinates = GetSkyWeightsCoordinates(clamp(normal.y, -1.0, 1.0), 0.0);
    return MixSkyColors(sky, lgx::textures_2d[sky_weights_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], coordinates, 0.0).zw);
}

#endif

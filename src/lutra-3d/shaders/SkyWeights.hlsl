#include "Brdf.hlsli"
#include "PushConstants.h"
#include "Sky.hlsli"

[[vk::push_constant]]
SkyWeightsConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> weights_images[];

static const uint sample_count = 512;

// Spreads the samples evenly over a square
float2 GetSamplePosition(uint index)
{
    return float2((index + 0.5) / sample_count, reversebits(index) * exp2(-32.0));
}

// The height of a direction that is given with z along another direction, which has a height itself
float GetHeight(float3 direction, float z_height)
{
    return direction.z * z_height + direction.x * sqrt(1.0 - z_height * z_height);
}

float3 GetDirectionAroundZ(float cos_angle, float turn)
{
    const float sin_angle = sqrt(1.0 - cos_angle * cos_angle);
    return float3(sin_angle * cos(2.0 * pi * turn), sin_angle * sin(2.0 * pi * turn), cos_angle);
}

// What a surface reflects that is seen straight from the front, picked by the GGX distribution
float2 AverageReflection(float height, float roughness)
{
    const float alpha = roughness * roughness;
    float2 sum = 0.0;
    float sum_of_shares = 0.0;
    for (uint i = 0; i < sample_count; i++)
    {
        const float2 position = GetSamplePosition(i);
        const float cos_angle = sqrt((1.0 - position.x) / (1.0 + (alpha * alpha - 1.0) * position.x));
        const float3 half_vector = GetDirectionAroundZ(cos_angle, position.y);
        const float3 to_light = 2.0 * half_vector.z * half_vector - float3(0.0, 0.0, 1.0);
        const float share = max(to_light.z, 0.0);
        sum += share * GetSkyWeights(GetHeight(to_light, height));
        sum_of_shares += share;
    }
    return sum / sum_of_shares;
}

float2 AverageDiffuseLight(float height)
{
    float2 sum = 0.0;
    for (uint i = 0; i < sample_count; i++)
    {
        const float2 position = GetSamplePosition(i);
        const float3 to_light = GetDirectionAroundZ(sqrt(1.0 - position.x), position.y);
        sum += GetSkyWeights(GetHeight(to_light, height));
    }
    return sum / sample_count;
}

// Red and green have the weights for GetBlurredSky, blue and alpha those for GetDiffuseSkylight
[numthreads(sky_weights_group_size, sky_weights_group_size, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    float height;
    float roughness;
    GetHeightAndRoughness(id.xy, height, roughness);
    weights_images[constants.sky_weights_image][id.xy] = float4(AverageReflection(height, roughness), AverageDiffuseLight(height));
}

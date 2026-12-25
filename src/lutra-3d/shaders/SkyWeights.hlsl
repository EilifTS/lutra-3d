#include "PushConstants.h"
#include "SampleDirections.hlsli"
#include "Sky.hlsli"

[[vk::push_constant]]
SkyWeightsConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> weights_images[];

static const uint sample_count = 512;

// The height of a direction that is given with z along another direction, which has a height itself
float GetHeight(float3 direction, float z_height)
{
    return direction.z * z_height + direction.x * sqrt(1.0 - z_height * z_height);
}

float2 AverageReflection(float height, float roughness)
{
    const float alpha = roughness * roughness;
    float2 sum = 0.0;
    float sum_of_shares = 0.0;
    for (uint i = 0; i < sample_count; i++)
    {
        const float3 to_light = ReflectAroundHalfVector(GetHalfVectorAroundZ(GetSamplePosition(i, sample_count), alpha));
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
        const float2 position = GetSamplePosition(i, sample_count);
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

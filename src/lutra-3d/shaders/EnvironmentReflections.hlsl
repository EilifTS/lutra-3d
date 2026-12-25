#include "Environment.hlsli"
#include "PushConstants.h"
#include "SampleDirections.hlsli"

[[vk::push_constant]]
EnvironmentReflectionsConstants constants;

LGX_STORAGE_IMAGES [[vk::image_format("rgba16f")]] RWTexture2D<float4> reflections_images[];

// Wide reflections need the most samples, and are in the mips with the fewest texels. The limit for a whole mip keeps the
// largest ones from taking too long for the GPU.
uint GetSampleCount(uint size)
{
    const uint most_samples = 4096;
    const uint most_samples_in_mip = 1 << 26;
    return min(most_samples, most_samples_in_mip / (size * size));
}

// Takes z to another direction
float3 TurnFromZ(float3 around_z, float3 direction)
{
    const float3 other_axis = abs(direction.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 x = normalize(cross(other_axis, direction));
    const float3 y = cross(direction, x);
    return around_z.x * x + around_z.y * y + around_z.z * direction;
}

// The average light from everything that is closer to this sample than to the others, and a bit more. A small and bright
// light would otherwise be hit by just a few samples and make spots. The density is that of the samples here.
float3 SampleEnvironment(float3 direction, float density, uint sample_count)
{
    const float overlap = 2.0;
    const float solid_angle = 1.0 / (sample_count * density);
    return SamplePanorama(constants.panorama_texture, direction, GetPanoramaMip(constants.panorama_texture, overlap * sqrt(solid_angle)));
}

float3 AverageReflection(float3 direction, float roughness, uint sample_count)
{
    const float alpha = roughness * roughness;
    float3 sum = 0.0;
    float sum_of_shares = 0.0;
    for (uint i = 0; i < sample_count; i++)
    {
        const float3 half_vector = GetHalfVectorAroundZ(GetSamplePosition(i, sample_count), alpha);
        const float3 to_light = ReflectAroundHalfVector(half_vector);
        const float share = to_light.z;
        if (share > 0.0)
        {
            const float distribution_divisor = half_vector.z * half_vector.z * (alpha * alpha - 1.0) + 1.0;
            const float density = alpha * alpha / (4.0 * pi * distribution_divisor * distribution_divisor);
            sum += share * SampleEnvironment(TurnFromZ(to_light, direction), density, sample_count);
            sum_of_shares += share;
        }
    }
    return sum / sum_of_shares;
}

float3 GetMirroredLight(float3 direction, uint size)
{
    const float texel_angle = sqrt(4.0 * pi) / size;
    return SamplePanorama(constants.panorama_texture, direction, GetPanoramaMip(constants.panorama_texture, texel_angle));
}

// The light that surfaces reflect from every direction, with another roughness in each mip
[numthreads(environment_group_size, environment_group_size, 1)]
void CS(uint3 id : SV_DispatchThreadID)
{
    const uint size = GetReflectionsSize(constants.mip, constants.roughest_mip);
    const float3 direction = GetEnvironmentDirection(id.xy, size);
    const float roughness = GetReflectionsRoughness(constants.mip, constants.roughest_mip);

    const bool is_mirror = constants.mip == 0;
    float3 light;
    if (is_mirror)
    {
        light = GetMirroredLight(direction, size);
    }
    else
    {
        light = AverageReflection(direction, roughness, GetSampleCount(size));
    }
    reflections_images[constants.reflections_image][id.xy] = float4(light, 1.0);
}

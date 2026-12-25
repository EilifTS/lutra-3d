#ifndef LUTRA_3D_SAMPLE_DIRECTIONS_HLSLI
#define LUTRA_3D_SAMPLE_DIRECTIONS_HLSLI
#include "Brdf.hlsli"

// Directions to average the light from everywhere, as it is reflected by a surface

// Spreads the samples evenly over a square
float2 GetSamplePosition(uint index, uint sample_count)
{
    return float2((index + 0.5) / sample_count, reversebits(index) * exp2(-32.0));
}

float3 GetDirectionAroundZ(float cos_angle, float turn)
{
    const float sin_angle = sqrt(1.0 - cos_angle * cos_angle);
    return float3(sin_angle * cos(2.0 * pi * turn), sin_angle * sin(2.0 * pi * turn), cos_angle);
}

// The direction between those to the light and the viewer, picked by the GGX distribution
float3 GetHalfVectorAroundZ(float2 sample_position, float alpha)
{
    const float cos_angle = sqrt((1.0 - sample_position.x) / (1.0 + (alpha * alpha - 1.0) * sample_position.x));
    return GetDirectionAroundZ(cos_angle, sample_position.y);
}

// What a surface reflects that is seen straight from the front
float3 ReflectAroundHalfVector(float3 half_vector)
{
    return 2.0 * half_vector.z * half_vector - float3(0.0, 0.0, 1.0);
}

#endif

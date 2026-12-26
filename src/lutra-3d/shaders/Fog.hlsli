#ifndef LUTRA_3D_FOG_HLSLI
#define LUTRA_3D_FOG_HLSLI
#include "Brdf.hlsli"
#include "LightingParameters.hlsli"
#include "Sky.hlsli"

// Far enough to be in fog until the horizon, however thin it is
static const float distance_to_sky = 1e6;

// How much fog there is below a height, apart from a constant. Heights are where the fog starts to get thinner, and in
// units of its thickness.
float GetFogBelow(float height)
{
    return height < 0.0 ? height - 1.0 : -exp(-height);
}

// How much light gets through the fog on the way from a position that is relative to the camera
float GetFogTransmittance(Fog fog, float3 relative_position, float3 direction, float distance)
{
    const float start = fog.camera_height + relative_position.y * fog.inverse_thickness;
    const float change = direction.y * distance * fog.inverse_thickness;
    const bool is_level = abs(change) < 1e-3;
    const float share = is_level ? exp(-max(start + 0.5 * change, 0.0)) : (GetFogBelow(start + change) - GetFogBelow(start)) / change;
    return exp(-fog.density * share * distance);
}

// What is seen in a direction where there is so much fog that nothing gets through. Light is scattered so often in it that it
// is about as bright as a surface that faces up, but the sun shines through it and makes a glow around itself.
float3 GetFogLight(LightingParameters lighting, float3 direction)
{
    // The Henyey-Greenstein phase function
    const float forward_share = 0.5;
    const float square = forward_share * forward_share;
    const float glow = (1.0 - square) / (4.0 * pi * pow(1.0 + square - 2.0 * forward_share * dot(direction, lighting.direction_to_sun), 1.5));
    const float3 up = float3(0.0, 1.0, 0.0);
    return lighting.fog.color * (GetDiffuseSkylight(lighting, up) + glow * lighting.sun_illuminance);
}

// Light that comes from a position to the camera. It is already multiplied by the coverage, which is less than one if
// something behind it is seen too.
float3 AddFog(LightingParameters lighting, float3 light, float coverage, float3 relative_position)
{
    if (lighting.fog.density == 0.0)
    {
        return light;
    }

    const float distance = length(relative_position);
    const float3 direction = relative_position / distance;
    const float transmittance = GetFogTransmittance(lighting.fog, 0.0, direction, distance);
    return transmittance * light + (1.0 - transmittance) * coverage * GetFogLight(lighting, direction);
}

// Light that gets to a position, which is relative to the camera, from a distance in a direction
float3 AddFogOnTheWay(LightingParameters lighting, float3 light, float3 relative_position, float3 direction, float distance)
{
    if (lighting.fog.density == 0.0)
    {
        return light;
    }
    return lerp(GetFogLight(lighting, direction), light, GetFogTransmittance(lighting.fog, relative_position, direction, distance));
}

// The average light from around a direction, as it is seen from a position that is relative to the camera
float3 GetBlurredSkyInFog(LightingParameters lighting, float3 relative_position, float3 direction, float roughness)
{
    const float3 sky = GetBlurredSky(lighting, direction, roughness);
    if (lighting.fog.density == 0.0)
    {
        return sky;
    }

    // What is below the horizon stands for the ground, which is near
    const float transmittance = GetFogTransmittance(lighting.fog, relative_position, direction, distance_to_sky);
    const float ground = GetSkyWeights(direction.y).y;
    return lerp(GetFogLight(lighting, direction), sky, lerp(transmittance, 1.0, ground));
}

#endif

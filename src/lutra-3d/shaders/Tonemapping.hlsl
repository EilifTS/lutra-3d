#include "FiniteLight.hlsli"
#include "FullscreenTriangle.hlsli"
#include "PushConstants.h"
#include <lutra-gfx/Bindless.hlsli>

[[vk::push_constant]]
TonemappingConstants constants;

// The Khronos PBR Neutral tone mapper, which keeps colors as they are up to a brightness of about 0.8, and makes
// brighter ones go towards white
float3 CompressHighlights(float3 color)
{
    const float compression_start = 0.8 - 0.04;
    const float desaturation = 0.15;

    const float smallest = min(color.r, min(color.g, color.b));
    color -= smallest < 0.08 ? smallest - 6.25 * smallest * smallest : 0.04;

    const float peak = max(color.r, max(color.g, color.b));
    if (peak < compression_start)
    {
        return color;
    }

    const float range = 1.0 - compression_start;
    const float compressed_peak = 1.0 - range * range / (peak + range - compression_start);
    const float whiteness = 1.0 - 1.0 / (desaturation * (peak - compressed_peak) + 1.0);
    return lerp(color * compressed_peak / peak, compressed_peak, whiteness);
}

float3 EncodeSrgb(float3 color)
{
    const float3 dark = 12.92 * color;
    const float3 bright = 1.055 * pow(abs(color), 1.0 / 2.4) - 0.055;
    return select(color <= 0.0031308, dark, bright);
}

// The lens spreads some of the light, which then is missing where it came from
float3 LoadLight(FullscreenVertex input)
{
    const float3 light = MakeFinite(lgx::textures_2d[constants.light_texture].Load(int3(input.position.xy, 0)).rgb);
    if (constants.bloom_texture == no_texture)
    {
        return light;
    }

    uint2 size;
    lgx::textures_2d[constants.light_texture].GetDimensions(size.x, size.y);
    const float3 spread_light = lgx::textures_2d[constants.bloom_texture].SampleLevel(lgx::samplers[lgx::linear_clamp], input.position.xy / size, 0.0).rgb;
    return lerp(light, spread_light, constants.bloom);
}

// This is done before the highlights are compressed, so that bright colors still have their differences and go smoothly
// towards white
float3 GradeColor(float3 color)
{
    color *= constants.tint;

    // A power keeps middle grey where it is, and nothing gets darker than black
    const float middle_grey = 0.18;
    const bool has_contrast = constants.contrast != 1.0;
    if (has_contrast)
    {
        color = MakeFinite(middle_grey * pow(color / middle_grey, constants.contrast));
    }

    const float luminance = dot(color, float3(0.2126, 0.7152, 0.0722));
    return max(color + (1.0 - constants.saturation) * (luminance - color), 0.0);
}

float4 PS(FullscreenVertex input) : SV_Target0
{
    const float3 color = CompressHighlights(GradeColor(LoadLight(input) * constants.exposure));
    return float4(constants.is_target_srgb != 0 ? color : EncodeSrgb(color), 1.0);
}

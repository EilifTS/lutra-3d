#include "FullscreenTriangle.hlsli"
#include "PushConstants.h"
#include <lutra-gfx/Bindless.hlsli>

// Copies the image for the water to read, since it can not read what it is drawn to

[[vk::push_constant]]
WaterBackgroundConstants constants;

struct Background
{
    float4 light : SV_Target0;
    float depth : SV_Target1;
};

Background PS(FullscreenVertex input)
{
    const int3 pixel = int3(input.position.xy, 0);
    Background output;
    output.light = lgx::textures_2d[constants.light_texture].Load(pixel);
    output.depth = lgx::textures_2d[constants.depth_texture].Load(pixel).r;
    return output;
}

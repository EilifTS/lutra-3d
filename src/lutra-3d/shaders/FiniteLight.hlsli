#pragma once

// More light than a texture can hold is infinite in it on some GPUs. Any maths with that soon gives something that is not a
// number, which would spread to the pixels around it.
float3 MakeFinite(float3 light)
{
    const float largest_light = 65504.0;
    return any(isnan(light)) ? 0.0 : min(light, largest_light);
}

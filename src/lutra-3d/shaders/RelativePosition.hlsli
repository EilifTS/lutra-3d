#ifndef LUTRA_3D_RELATIVE_POSITION_HLSLI
#define LUTRA_3D_RELATIVE_POSITION_HLSLI
#include "LitSurface.hlsli"

// Of what a pixel shows, relative to the camera. False if that is only the sky.
bool LoadRelativePosition(GeometryTextures textures, LightingParameters lighting, int2 pixel, float2 image_size, out float3 relative_position)
{
    const float2 middle_of_pixel = pixel + 0.5;
    const float depth = LoadDepth(textures, float4(middle_of_pixel, 0.0, 1.0));
    relative_position = 0.0;
    if (depth == 0.0)
    {
        return false;
    }
    relative_position = GetRay(lighting, 2.0 * middle_of_pixel / image_size - 1.0) * (lighting.near_plane / depth);
    return true;
}

#endif

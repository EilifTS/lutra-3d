#ifndef LUTRA_3D_SRGB_HLSLI
#define LUTRA_3D_SRGB_HLSLI

float3 EncodeSrgb(float3 color)
{
    const float3 dark = 12.92 * color;
    const float3 bright = 1.055 * pow(abs(color), 1.0 / 2.4) - 0.055;
    return select(color <= 0.0031308, dark, bright);
}

#endif

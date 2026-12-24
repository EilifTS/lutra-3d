#ifndef LUTRA_3D_OCTAHEDRAL_HLSLI
#define LUTRA_3D_OCTAHEDRAL_HLSLI

// Unit vectors as a position between -1 and 1 on an octahedron that is folded out into a square

float2 FoldLowerHalf(float2 position)
{
    return (1.0 - abs(position.yx)) * select(position >= 0.0, 1.0, -1.0);
}

float2 EncodeOctahedral(float3 direction)
{
    const float3 on_octahedron = direction / (abs(direction.x) + abs(direction.y) + abs(direction.z));
    return on_octahedron.z >= 0.0 ? on_octahedron.xy : FoldLowerHalf(on_octahedron.xy);
}

float3 DecodeOctahedral(float2 position)
{
    const float z = 1.0 - abs(position.x) - abs(position.y);
    return normalize(float3(z >= 0.0 ? position : FoldLowerHalf(position), z));
}

uint PackSnorm16x2(float2 values)
{
    const int2 rounded = int2(round(clamp(values, -1.0, 1.0) * 32767.0));
    return (rounded.x & 0xFFFF) | (rounded.y << 16);
}

float2 UnpackSnorm16x2(uint packed)
{
    const int2 sign_extended = int2(packed << 16, packed) >> 16;
    return max(sign_extended / 32767.0, -1.0);
}

#endif

#ifndef LUTRA_3D_G_BUFFER_HLSLI
#define LUTRA_3D_G_BUFFER_HLSLI
#include "Brdf.hlsli"
#include "Octahedral.hlsli"

// What the lighting needs to know about each pixel
struct GBuffer
{
    float4 base_color_metallic : SV_Target0;
    float4 normal_roughness_occlusion : SV_Target1;
    float4 light : SV_Target2;
    float2 motion : SV_Target3;
};

GBuffer CreateGBuffer(Surface surface, float3 emissive, float2 motion)
{
    GBuffer output;
    output.base_color_metallic = float4(surface.base_color, surface.metallic);
    output.normal_roughness_occlusion = float4(EncodeOctahedral(surface.normal), surface.roughness, surface.occlusion);
    output.light = float4(emissive, 0.0);
    output.motion = motion;
    return output;
}

#endif

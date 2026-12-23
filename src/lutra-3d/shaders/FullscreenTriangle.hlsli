#ifndef LUTRA_3D_FULLSCREEN_TRIANGLE_HLSLI
#define LUTRA_3D_FULLSCREEN_TRIANGLE_HLSLI

struct FullscreenVertex
{
    float4 position : SV_Position;

    // From -1 to 1, with y pointing down
    float2 screen_position : TEXCOORD0;
};

FullscreenVertex VS(uint vertex_id : SV_VertexID)
{
    FullscreenVertex output;
    output.screen_position = float2(vertex_id == 1 ? 3.0 : -1.0, vertex_id == 2 ? 3.0 : -1.0);
    output.position = float4(output.screen_position, 0.0, 1.0);
    return output;
}

#endif

#include "PushConstants.h"
#include "Srgb.hlsli"
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-gfx/Bindless.hlsli>

[[vk::push_constant]]
LineConstants constants;

LGX_STORAGE_BUFFERS StructuredBuffer<Line> line_buffers[];

struct Varyings
{
    float4 position : SV_Position;
    nointerpolation float3 color : TEXCOORD0;
};

Varyings VS(uint vertex_id : SV_VertexID)
{
    const Line drawn_line = line_buffers[constants.line_buffer][vertex_id / line_vertex_count];
    const bool is_start = vertex_id % line_vertex_count == 0;
    const float3 position = is_start ? drawn_line.start : drawn_line.end;

    Varyings output;
    output.position = mul(constants.clip_from_relative, float4(position - constants.camera_position, 1.0));
    output.color = constants.is_target_srgb != 0 ? drawn_line.color : EncodeSrgb(drawn_line.color);
    return output;
}

float LoadDepth(int2 pixel)
{
    return lgx::textures_2d[constants.depth_texture].Load(int3(pixel, 0)).r;
}

// How much the depth of a surface changes from this pixel to the next along one axis. The smaller change is used, since the
// other can be to something else behind an edge. At the border of the image both are to the same pixel, since there is
// nothing to read outside.
float GetSlope(int2 pixel, int2 last_pixel, float depth, int2 axis)
{
    const int2 before = abs(pixel - axis);
    const int2 after = last_pixel - abs(last_pixel - pixel - axis);
    return min(abs(LoadDepth(before) - depth), abs(LoadDepth(after) - depth));
}

// Many lines are on a surface, whose depth at the middle of the pixel is not quite that of the line
bool IsHidden(float4 position)
{
    uint2 image_size;
    lgx::textures_2d[constants.depth_texture].GetDimensions(image_size.x, image_size.y);
    const int2 last_pixel = int2(image_size) - 1;
    const int2 pixel = int2(position.xy);

    const float surface_depth = LoadDepth(pixel);
    const float slope = GetSlope(pixel, last_pixel, surface_depth, int2(1, 0)) + GetSlope(pixel, last_pixel, surface_depth, int2(0, 1));
    const float allowed_share = 0.002;
    return position.z < (1.0 - allowed_share) * surface_depth - slope;
}

float4 PS(Varyings input) : SV_Target0
{
    if (IsHidden(input.position))
    {
        discard;
    }
    return float4(input.color, 1.0);
}

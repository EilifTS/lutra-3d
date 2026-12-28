#include "PushConstants.h"
#include "Scene.hlsli"
#include "SurfaceTextures.hlsli"
#include "Sway.hlsli"

[[vk::push_constant]]
GeometryConstants constants;

struct Varyings
{
    float4 position : SV_Position;
#ifdef IS_CUTOUT
    float2 texture_coordinates : TEXCOORD0;
    nointerpolation uint material_index : TEXCOORD1;
#endif
};

// The ids include the vertex offset and first instance of the draw
Varyings VS(uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID)
{
    const View view = view_buffers[constants.view_buffer][constants.view_index];
    const VertexPosition position = position_buffers[constants.position_buffer][vertex_id];
    const uint instance_index = index_buffers[constants.visible_instance_buffer][instance_id];
    const Instance instance = instance_buffers[constants.instance_buffer][instance_index];
    const float sway = material_buffers[constants.material_buffer][instance.material_index].sway;
    const float3 relative_position = GetSwayingPosition(position, instance.transform, view, wind_buffers[constants.wind_buffer][current_wind], sway);

    Varyings output;
    output.position = mul(view.clip_from_relative, float4(relative_position, 1.0));
#ifdef IS_CUTOUT
    output.texture_coordinates = GetTextureCoordinates(attribute_buffers[constants.attribute_buffer][vertex_id]);
    output.material_index = instance.material_index;
#endif
    return output;
}

// Only the depth is kept
void PS(Varyings input)
{
#ifdef IS_CUTOUT
    const Material material = material_buffers[constants.material_buffer][input.material_index];
    if (SampleTexture(material.base_color_texture, input.texture_coordinates).a < material.alpha_cutoff)
    {
        discard;
    }
#endif
}

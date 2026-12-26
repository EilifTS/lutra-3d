#include <lutra-3d/internal/ScreenReflections.h>
#include <lutra-gfx/GpuTimer.h>

#include "FullscreenTriangle.h"
#include "shaders/BlurredLight.cs.h"
#include "shaders/PushConstants.h"
#include "shaders/ScreenReflections.ps.h"
#include "shaders/ScreenReflections.vs.h"

namespace l3d
{
	ScreenReflections::ScreenReflections(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, PipelineCreation pipeline_creation)
		: ctx(&ctx)
		, blur_pipeline(ctx, {
			.cs_code = BlurredLight_cs,
			.push_constant_size = sizeof(gpu::BlurredLightConstants),
		}, pipeline_creation)
		, pipeline(ctx, {
			.vs_code = ScreenReflections_vs,
			.ps_code = ScreenReflections_ps,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(gpu::ScreenReflectionsConstants),
		}, pipeline_creation)
	{
	}

	void ScreenReflections::RemoveTexture()
	{
		blurred_light = {};
	}

	void ScreenReflections::CreateMissingTexture(u32 width, u32 height)
	{
		const bool has_texture = blurred_light.internal != nullptr;
		if (has_texture)
		{
			return;
		}
		blurred_light = lgx::Texture(*ctx, {
			.width = width,
			.height = height,
			.format = lgx::TextureFormat::RGBA16Float,
			.mip_count = lgx::CalculateMipCount(width, height),
			.storage = true,
		});
	}

	void ScreenReflections::Render(lgx::CommandBuffer& cmd_buf, lgx::RenderTarget& light, const gpu::GeometryTextures& textures, const Inputs& inputs)
	{
		const lgx::GpuTimer timer(cmd_buf, "Reflections");
		CreateMissingTexture(light.Width(), light.Height());
		BlurLight(cmd_buf, light);

		const gpu::ScreenReflectionsConstants constants{
			.textures = textures,
			.view_buffer = inputs.view_buffer,
			.lighting_buffer = inputs.lighting_buffer,
			.occlusion_texture = inputs.occlusion_texture,
			.blurred_light_texture = blurred_light.Index(),
			.distance = inputs.distance,
			.lowest_height = inputs.lowest_height,
			.has_history = inputs.has_history ? 1u : 0u,
			.pattern_shift = { inputs.pattern_shift.x(), inputs.pattern_shift.y() },
		};
		cmd_buf.Barrier(light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, pipeline.Get(), constants, light.DefaultView(), light.Width(), light.Height());
	}

	void ScreenReflections::BlurLight(lgx::CommandBuffer& cmd_buf, lgx::RenderTarget& light)
	{
		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
		cmd_buf.BindPipeline(blur_pipeline.Get());
		for (u32 mip = 0; mip < blurred_light.MipCount(); mip++)
		{
			const bool is_first = mip == 0;
			const gpu::BlurredLightConstants constants{
				.source_texture = is_first ? light.Index() : blurred_light.Index(),
				.source_mip = is_first ? 0 : mip - 1,
				.target_image = blurred_light.StorageIndex(mip),
				.is_first = is_first ? 1u : 0u,
			};
			cmd_buf.PushConstants(&constants, sizeof(constants));

			const auto get_group_count = [mip](u32 size) { return (lgx::CalculateMipSize(size, mip) + gpu::blurred_light_group_size - 1) / gpu::blurred_light_group_size; };
			cmd_buf.Dispatch(get_group_count(blurred_light.Width()), get_group_count(blurred_light.Height()), 1);
			cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
		}
	}
}

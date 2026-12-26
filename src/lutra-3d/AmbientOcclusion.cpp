#include <lutra-3d/internal/AmbientOcclusion.h>
#include <lutra-gfx/GpuTimer.h>

#include "FullscreenTriangle.h"
#include "shaders/AmbientOcclusion.ps.h"
#include "shaders/AmbientOcclusion.vs.h"
#include "shaders/AmbientOcclusionBlur.ps.h"
#include "shaders/AmbientOcclusionBlur.vs.h"
#include "shaders/PushConstants.h"

namespace l3d
{
	/* Only two of the channels are used */
	static constexpr lgx::TextureFormat occlusion_format = lgx::TextureFormat::RGBA8;

	AmbientOcclusion::AmbientOcclusion(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: pipeline(ctx, {
			.vs_code = AmbientOcclusion_vs,
			.ps_code = AmbientOcclusion_ps,
			.color_formats = { occlusion_format },
			.push_constant_size = sizeof(gpu::AmbientOcclusionConstants),
		}, pipeline_creation)
		, blur_pipeline(ctx, {
			.vs_code = AmbientOcclusionBlur_vs,
			.ps_code = AmbientOcclusionBlur_ps,
			.color_formats = { occlusion_format },
			.push_constant_size = sizeof(gpu::AmbientOcclusionBlurConstants),
		}, pipeline_creation)
	{
	}

	void AmbientOcclusion::CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		noisy_occlusion = lgx::RenderTarget(ctx, width, height, occlusion_format);
		occlusion = lgx::RenderTarget(ctx, width, height, occlusion_format);
	}

	static bool is_black(const lma::vec3& color)
	{
		return color.x() <= 0.0f && color.y() <= 0.0f && color.z() <= 0.0f;
	}

	static bool is_dark(const Sky& sky)
	{
		const bool has_environment = sky.environment != EnvironmentHandle{};
		if (has_environment)
		{
			return sky.environment_brightness <= 0.0f;
		}
		return is_black(sky.zenith) && is_black(sky.horizon) && is_black(sky.ground);
	}

	template <typename Constants>
	static void draw(lgx::CommandBuffer& cmd_buf, lgx::GraphicsPipeline& pipeline, const Constants& constants, lgx::RenderTarget& target)
	{
		cmd_buf.Barrier(target, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, pipeline, constants, target.DefaultView(), target.Width(), target.Height());
		cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
	}

	u32 AmbientOcclusion::Render(lgx::CommandBuffer& cmd_buf, const gpu::GeometryTextures& textures, u32 lighting_buffer, const Sky& sky, const lma::vec2& pattern_shift)
	{
		if (is_dark(sky) || sky.occlusion_distance <= 0.0f)
		{
			return gpu::no_texture;
		}

		const lgx::GpuTimer timer(cmd_buf, "Ambient occlusion");
		const gpu::AmbientOcclusionConstants constants{
			.textures = textures,
			.lighting_buffer = lighting_buffer,
			.distance = sky.occlusion_distance,
			.direction_shift = pattern_shift.x(),
			.step_shift = pattern_shift.y(),
		};
		draw(cmd_buf, pipeline.Get(), constants, noisy_occlusion);

		const gpu::AmbientOcclusionBlurConstants blur_constants{
			.textures = textures,
			.lighting_buffer = lighting_buffer,
			.occlusion_texture = noisy_occlusion.Index(),
			.distance = sky.occlusion_distance,
		};
		draw(cmd_buf, blur_pipeline.Get(), blur_constants, occlusion);
		return occlusion.Index();
	}
}

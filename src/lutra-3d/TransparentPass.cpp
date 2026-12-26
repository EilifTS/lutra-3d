#include <lutra-3d/internal/TransparentPass.h>

#include "shaders/Particles.ps.h"
#include "shaders/Particles.vs.h"
#include "shaders/PushConstants.h"
#include "shaders/Transparent.ps.h"
#include "shaders/Transparent.vs.h"
#include "shaders/TransparentBack.ps.h"

namespace l3d
{
	static constexpr lgx::TextureFormat particle_share_format = lgx::TextureFormat::R8Unorm;

	static lgx::GraphicsPipelineInfo get_transparent_pipeline_info(lgx::TextureFormat light_format, bool is_back)
	{
		lgx::GraphicsPipelineInfo info{
			.vs_code = Transparent_vs,
			.ps_code = Transparent_ps,
			.ds_info = { .depth_enabled = true, .depth_write_enabled = false },
			.cull_back_faces = true,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format, particle_share_format },
			.push_constant_size = sizeof(gpu::TransparentConstants),
		};
		if (is_back)
		{
			/* A pipeline can only leave out the backs of triangles, so this shader does it with the fronts */
			info.ps_code = TransparentBack_ps;
			info.cull_back_faces = false;
		}
		return info;
	}

	TransparentPass::TransparentPass(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, PipelineCreation pipeline_creation)
		: back_pipeline(ctx, get_transparent_pipeline_info(light_format, true), pipeline_creation)
		, front_pipeline(ctx, get_transparent_pipeline_info(light_format, false), pipeline_creation)
		, particle_pipeline(ctx, {
			.vs_code = Particles_vs,
			.ps_code = Particles_ps,
			.ds_info = { .depth_enabled = true, .depth_write_enabled = false },
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format, particle_share_format },
			.push_constant_size = sizeof(gpu::ParticleConstants),
		}, pipeline_creation)
	{
	}

	void TransparentPass::CreateRenderTarget(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		particle_share = lgx::RenderTarget(ctx, width, height, particle_share_format);
	}

	void TransparentPass::Render(lgx::CommandBuffer& cmd_buf, const Targets& targets, const Contents& contents, const Inputs& inputs)
	{
		const gpu::TransparentConstants constants{
			.geometry = inputs.geometry,
			.lighting_buffer = inputs.lighting_buffer,
			.light_buffer = inputs.light_buffer,
			.light_count = inputs.light_count,
		};
		const gpu::ParticleConstants particle_constants{
			.particle_buffer = contents.particles.Particles().Index(),
			.view_buffer = inputs.geometry.view_buffer,
			.lighting_buffer = inputs.lighting_buffer,
			.light_buffer = inputs.light_buffer,
			.light_count = inputs.light_count,
			.depth_texture = targets.depth.Index(),
			.exposure = inputs.exposure,
		};

		cmd_buf.Barrier(targets.light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(particle_share, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = targets.light.DefaultView() }, { .view = particle_share.DefaultView(), .clear_color = lgx::Color{} } },
			.depth_target = { .view = targets.depth.DefaultView(), .is_read_only = true },
			.width = targets.light.Width(),
			.height = targets.light.Height(),
		});
		for (const TransparentDraws::Range& range : contents.draws.Ranges())
		{
			if (range.kind == TransparentDraws::Kind::Particle)
			{
				cmd_buf.BindPipeline(particle_pipeline.Get());
				cmd_buf.PushConstants(&particle_constants, sizeof(particle_constants));
				cmd_buf.BindIndexBuffer(contents.particles.Indices(), lgx::IndexFormat::U32);
				cmd_buf.DrawIndexed(gpu::particle_index_count * range.count, 1, gpu::particle_index_count * range.first);
				continue;
			}
			cmd_buf.BindPipeline(range.kind == TransparentDraws::Kind::Back ? back_pipeline.Get() : front_pipeline.Get());
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.BindIndexBuffer(contents.mesh_indices, lgx::IndexFormat::U32);
			cmd_buf.DrawIndexedIndirect(contents.draws.Buffers().Arguments(), range.count, range.first * sizeof(lgx::DrawIndexedArguments));
		}
		cmd_buf.EndRendering();
		cmd_buf.Barrier(particle_share, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
	}
}

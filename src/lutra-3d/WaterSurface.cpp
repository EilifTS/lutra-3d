#include <lutra-3d/internal/WaterSurface.h>
#include <cmath>
#include <vector>

#include "shaders/PushConstants.h"
#include "shaders/Water.ps.h"
#include "shaders/Water.vs.h"
#include "shaders/WaterBackground.ps.h"
#include "shaders/WaterBackground.vs.h"

namespace l3d
{
	static constexpr lgx::TextureFormat depth_copy_format = lgx::TextureFormat::R32Float;

	WaterSurface::WaterSurface(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, lgx::TextureFormat motion_format, PipelineCreation pipeline_creation)
		: ctx(&ctx)
		, light_format(light_format)
		, copy_pipeline(ctx, {
			.vs_code = WaterBackground_vs,
			.ps_code = WaterBackground_ps,
			.color_formats = { light_format, depth_copy_format },
			.push_constant_size = sizeof(gpu::WaterBackgroundConstants),
		}, pipeline_creation)
		, surface_pipeline(ctx, {
			.vs_code = Water_vs,
			.ps_code = Water_ps,
			.ds_info = { .depth_enabled = true },
			.cull_back_faces = true,
			.color_formats = { light_format, motion_format },
			.push_constant_size = sizeof(gpu::WaterConstants),
		}, pipeline_creation)
		, wave_tiles(ctx, pipeline_creation)
	{
	}

	void WaterSurface::RemoveRenderTargets()
	{
		light_behind = {};
		depth_behind = {};
	}

	void WaterSurface::Render(lgx::CommandBuffer& cmd_buf, const Water& water, const lma::vec3& camera_position, const Targets& targets, const Inputs& inputs)
	{
		CreateMissingResources(cmd_buf, targets.light.Width(), targets.light.Height());
		const WaveTiles::Totals waves = wave_tiles.Render(cmd_buf, water, camera_position);
		UploadWater(cmd_buf, water, waves, camera_position, inputs.jitter);
		CopyWhatIsBehind(cmd_buf, targets);
		DrawSurface(cmd_buf, targets, inputs);
		time_of_last_image = water.time;
	}

	/* Of one sector. The vertices of each ring follow each other, from the inside out. */
	static std::vector<u16> create_indices()
	{
		constexpr u32 vertices_per_ring = gpu::water_segments_per_sector + 1;
		std::vector<u16> indices{};
		indices.reserve(gpu::water_index_count);
		for (u32 ring = 0; ring < gpu::water_ring_count; ring++)
		{
			for (u32 segment = 0; segment < gpu::water_segments_per_sector; segment++)
			{
				const u32 inner = ring * vertices_per_ring + segment;
				const u32 outer = inner + vertices_per_ring;
				for (const u32 index : { inner, outer, outer + 1, inner, outer + 1, inner + 1 })
				{
					indices.push_back(static_cast<u16>(index));
				}
			}
		}
		return indices;
	}

	void WaterSurface::CreateMissingResources(lgx::CommandBuffer& cmd_buf, u32 width, u32 height)
	{
		const bool has_buffers = index_buffer.internal != nullptr;
		if (!has_buffers)
		{
			const std::vector<u16> indices = create_indices();
			const u64 size = indices.size() * sizeof(u16);
			index_buffer = lgx::Buffer(*ctx, size, lgx::BufferType::StorageBuffer);
			cmd_buf.ScheduleUpload(indices.data(), size, index_buffer);
			cmd_buf.Barrier(index_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::IndexRead);

			water_buffer = lgx::Buffer(*ctx, sizeof(gpu::WaterParameters), lgx::BufferType::StorageBuffer);
		}

		const bool has_render_targets = light_behind.internal != nullptr;
		if (!has_render_targets)
		{
			light_behind = lgx::RenderTarget(*ctx, width, height, light_format);
			depth_behind = lgx::RenderTarget(*ctx, width, height, depth_copy_format);
		}
	}

	/* The water moves as far to the sides as it does up and down, which makes the tops of the waves sharp. With steep waves the
	   surface would go through itself. */
	static float get_sideways_share(float slope_variance)
	{
		constexpr float largest_standard_deviation = 0.3f;
		const float standard_deviation = std::sqrt(slope_variance);
		return standard_deviation > largest_standard_deviation ? largest_standard_deviation / standard_deviation : 1.0f;
	}

	void WaterSurface::UploadWater(lgx::CommandBuffer& cmd_buf, const Water& water, const WaveTiles::Totals& waves, const lma::vec3& camera_position, const lma::vec2& jitter)
	{
		const bool has_waves = waves.longest_wave_number > 0.0f;
		const gpu::WaterParameters parameters{
			.absorption = water.absorption,
			.height_from_camera = water.height - camera_position.y(),
			.scattering = water.scattering,
			.sideways_share = has_waves ? get_sideways_share(waves.drawn_slope_variance) : 0.0f,
			.unseen_slope_variance = waves.unseen_slope_variance,
			.longest_moving_wave_number = time_of_last_image != water.time ? waves.longest_wave_number : 0.0f,
			.jitter = jitter,
		};
		cmd_buf.Barrier(water_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(&parameters, sizeof(parameters), water_buffer);
		cmd_buf.Barrier(water_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void WaterSurface::CopyWhatIsBehind(lgx::CommandBuffer& cmd_buf, const Targets& targets)
	{
		const gpu::WaterBackgroundConstants constants{
			.light_texture = targets.light.Index(),
			.depth_texture = targets.depth.Index(),
		};

		cmd_buf.Barrier(targets.light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(light_behind, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(depth_behind, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = light_behind.DefaultView() }, { .view = depth_behind.DefaultView() } },
			.width = targets.light.Width(),
			.height = targets.light.Height(),
		});
		cmd_buf.BindPipeline(copy_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(3, 1);
		cmd_buf.EndRendering();
		cmd_buf.Barrier(light_behind, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(depth_behind, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
	}

	void WaterSurface::DrawSurface(lgx::CommandBuffer& cmd_buf, const Targets& targets, const Inputs& inputs)
	{
		const gpu::WaterConstants constants{
			.view_buffer = inputs.view_buffer,
			.lighting_buffer = inputs.lighting_buffer,
			.light_buffer = inputs.light_buffer,
			.light_count = inputs.light_count,
			.water_buffer = water_buffer.Index(),
			.wave_tile_buffer = wave_tiles.TileBufferIndex(),
			.light_behind_texture = light_behind.Index(),
			.depth_behind_texture = depth_behind.Index(),
			.blurred_light_texture = inputs.blurred_light_texture,
			.normal_texture = inputs.normal_texture,
			.reflection_distance = inputs.reflection_distance,
		};

		cmd_buf.Barrier(targets.light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(targets.motion, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(targets.depth, lgx::ResourceUsage::DepthRead, lgx::ResourceUsage::DepthAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = targets.light.DefaultView() }, { .view = targets.motion.DefaultView() } },
			.depth_target = { .view = targets.depth.DefaultView() },
			.width = targets.light.Width(),
			.height = targets.light.Height(),
		});
		cmd_buf.BindPipeline(surface_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.BindIndexBuffer(index_buffer, lgx::IndexFormat::U16);
		cmd_buf.DrawIndexed(gpu::water_index_count, gpu::water_sector_count);
		cmd_buf.EndRendering();
		cmd_buf.Barrier(targets.motion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(targets.depth, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::DepthRead);
	}
}

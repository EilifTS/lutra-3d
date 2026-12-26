#include <lutra-3d/internal/WaterSurface.h>
#include <lutra-math/Angle.h>
#include <algorithm>
#include <array>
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
		UploadWater(cmd_buf, water, camera_position, inputs.jitter);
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
			wave_buffer = lgx::Buffer(*ctx, gpu::wave_count * sizeof(gpu::Wave), lgx::BufferType::StorageBuffer);
		}

		const bool has_render_targets = light_behind.internal != nullptr;
		if (!has_render_targets)
		{
			light_behind = lgx::RenderTarget(*ctx, width, height, light_format);
			depth_behind = lgx::RenderTarget(*ctx, width, height, depth_copy_format);
		}
	}

	/* Multiples of an irrational number are spread evenly from 0 to 1, without a pattern */
	static double get_spread_share(u32 index, double irrational_number)
	{
		const double multiple = (index + 1) * irrational_number;
		return multiple - std::floor(multiple);
	}

	/* The last ones are the shortest. All of them are equally steep, as in the wind at sea. */
	static std::array<gpu::Wave, gpu::wave_count> create_waves(const Water& water, const lma::vec3& camera_position)
	{
		constexpr double gravity = 9.81;
		constexpr double shortest_length = 0.006;
		constexpr float smallest_wave_length = 0.01f;
		constexpr double full_turn = 2.0 * lma::pi;

		std::array<gpu::Wave, gpu::wave_count> waves{};
		const lma::vec2 wind = water.wind_direction / std::hypot(water.wind_direction.x(), water.wind_direction.y());
		double sum_of_squares = 0.0;
		for (u32 i = 0; i < gpu::wave_count; i++)
		{
			const double share = static_cast<double>(i) / (gpu::wave_count - 1);
			const double wave_number = full_turn / (std::max(water.wave_length, smallest_wave_length) * std::pow(shortest_length, share));

			/* The wind turns short waves more easily, so they go in more directions */
			const double largest_turn = lma::Angle::FromDegrees(static_cast<float>(25.0 + 55.0 * share)).ToRadians();
			const double turn = largest_turn * (2.0 * get_spread_share(i, 0.7548776662466927) - 1.0);
			const double x = wave_number * (std::cos(turn) * wind.x() - std::sin(turn) * wind.y());
			const double z = wave_number * (std::sin(turn) * wind.x() + std::cos(turn) * wind.y());

			/* The shaders add this to positions relative to the camera, which stays exact far away from the origin and after a
			   long time */
			const double phase = x * camera_position.x() + z * camera_position.z() + full_turn * get_spread_share(i, 0.5698402909980532);
			const double angular_speed = std::sqrt(gravity * wave_number);
			waves[i] = {
				.wave_vector = { static_cast<float>(x), static_cast<float>(z) },
				.amplitude = static_cast<float>(1.0 / wave_number),
				.phase = static_cast<float>(std::fmod(phase - angular_speed * water.time, full_turn)),
			};
			sum_of_squares += 1.0 / (wave_number * wave_number);
		}

		/* The height of the large waves at sea is close to four times the standard deviation of the height of the surface */
		const float steepness = std::max(water.wave_height, 0.0f) / static_cast<float>(4.0 * std::sqrt(0.5 * sum_of_squares));
		for (gpu::Wave& wave : waves)
		{
			wave.amplitude *= steepness;
		}
		return waves;
	}

	static gpu::WaterParameters create_parameters(const Water& water, const std::array<gpu::Wave, gpu::wave_count>& waves, const lma::vec3& camera_position, bool have_waves_moved, const lma::vec2& jitter)
	{
		const float steepness = waves[0].amplitude * std::hypot(waves[0].wave_vector.x(), waves[0].wave_vector.y());

		/* The water moves as far to the sides as it does up and down, which makes the tops sharp. If all waves were at their
		   top at once, the surface would go through itself with more than this. */
		constexpr float largest_sum = 0.9f;
		const float sum_of_steepness = steepness * gpu::wave_count;
		const float sideways_share = sum_of_steepness > largest_sum ? largest_sum / sum_of_steepness : 1.0f;

		/* As if there were half as many waves again that are even shorter */
		const float slope_variance = 0.5f * gpu::wave_count * (0.5f * steepness * steepness);
		return {
			.absorption = water.absorption,
			.height_from_camera = water.height - camera_position.y(),
			.scattering = water.scattering,
			.sideways_share = sideways_share,
			.unseen_slope_variance = slope_variance,
			.have_waves_moved = have_waves_moved ? 1u : 0u,
			.jitter = jitter,
		};
	}

	void WaterSurface::UploadWater(lgx::CommandBuffer& cmd_buf, const Water& water, const lma::vec3& camera_position, const lma::vec2& jitter)
	{
		const std::array<gpu::Wave, gpu::wave_count> waves = create_waves(water, camera_position);
		const bool have_waves_moved = water.wave_height > 0.0f && time_of_last_image != water.time;
		const gpu::WaterParameters parameters = create_parameters(water, waves, camera_position, have_waves_moved, jitter);

		cmd_buf.Barrier(water_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.Barrier(wave_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(&parameters, sizeof(parameters), water_buffer);
		cmd_buf.ScheduleUpload(waves.data(), sizeof(waves), wave_buffer);
		cmd_buf.Barrier(water_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(wave_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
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
			.wave_buffer = wave_buffer.Index(),
			.light_behind_texture = light_behind.Index(),
			.depth_behind_texture = depth_behind.Index(),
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

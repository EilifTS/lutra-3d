#include <lutra-3d/internal/WaveSpectrum.h>
#include <lutra-3d/internal/WaveTiles.h>
#include <algorithm>
#include <cmath>

#include "shaders/PushConstants.h"
#include "shaders/WaveSpectrum.cs.h"
#include "shaders/WaveTransform.cs.h"

namespace l3d
{
	static constexpr float full_turn = static_cast<float>(2.0 * lma::pi);

	WaveTiles::WaveTiles(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: ctx(&ctx)
		, spectrum_pipeline(ctx, {
			.cs_code = WaveSpectrum_cs,
			.push_constant_size = sizeof(gpu::WaveSpectrumConstants),
		}, pipeline_creation)
		, transform_pipeline(ctx, {
			.cs_code = WaveTransform_cs,
			.push_constant_size = sizeof(gpu::WaveTransformConstants),
		}, pipeline_creation)
	{
	}

	struct WaveVariances
	{
		float height{};
		float drawn_slope{};
		float unseen_slope{};
	};

	/* The sum of all lengths of waves */
	static WaveVariances get_variances(const gpu::WaveSpectrum& spectrum)
	{
		constexpr float largest_wave_number = 3000.0f;
		constexpr float step = 0.1f;

		WaveVariances variances{};
		for (float wave_number = 0.2f * spectrum.large_wave_number; wave_number < largest_wave_number; wave_number *= std::exp(step))
		{
			const float slope = step * gpu::GetSlopeVariance(spectrum, wave_number);
			const float drawn_share = gpu::GetDrawnShare(wave_number);
			variances.height += slope / (wave_number * wave_number);
			variances.drawn_slope += drawn_share * slope;
			variances.unseen_slope += (1.0f - drawn_share) * slope;
		}
		return variances;
	}

	static float get_wave_length(const Water& water)
	{
		constexpr float smallest_wave_length = 0.01f;
		return std::max(water.wave_length, smallest_wave_length);
	}

	static gpu::WaveSpectrum create_spectrum(const Water& water)
	{
		constexpr float gravity = 9.81f;
		constexpr float smallest_wind_speed = 0.01f;
		const float wind_speed = std::max(water.wind_speed, 0.0f);
		const float large_wave_number = full_turn / get_wave_length(water);

		/* Waves get as long as those that are as fast as the wind, if it blows for long enough. Of those, only the ones that
		   are shorter than the large waves are added. */
		const float wave_number_at_wind_speed = 0.73f * gravity / std::pow(std::max(wind_speed, smallest_wind_speed), 2.0f);

		/* All waves together are about as steep as in "Measurement of the Roughness of the Sea Surface from Photographs of the
		   Sun's Glitter" by Cox and Munk */
		constexpr float slope_variance_per_wind_speed = 0.00073f;

		gpu::WaveSpectrum spectrum{
			.wind_direction = water.wind_direction,
			.large_wave_number = large_wave_number,
			.wind_wave_number = std::max(gpu::shortest_large_wave * large_wave_number, wave_number_at_wind_speed),
			.wind_slope_variance = slope_variance_per_wind_speed * wind_speed,
			.time = static_cast<float>(water.time / gpu::wave_repeat_time - std::floor(water.time / gpu::wave_repeat_time)),
		};

		/* The height of the large waves at sea is close to four times the standard deviation of the height of the surface */
		const float standard_deviation = 0.25f * std::max(water.wave_height, 0.0f);
		const float height_variance_of_wind = get_variances(spectrum).height;
		const float height_variance = get_variances({ .large_wave_number = large_wave_number, .large_slope_variance = 1.0f, .wind_wave_number = spectrum.wind_wave_number }).height;
		spectrum.large_slope_variance = std::max(standard_deviation * standard_deviation - height_variance_of_wind, 0.0f) / height_variance;
		return spectrum;
	}

	WaveTiles::Totals WaveTiles::Render(lgx::CommandBuffer& cmd_buf, const Water& water, const lma::vec3& camera_position)
	{
		CreateMissingResources();

		const gpu::WaveSpectrum spectrum = create_spectrum(water);
		const bool has_large_waves = spectrum.large_slope_variance > 0.0f;
		const bool has_waves = has_large_waves || spectrum.wind_slope_variance > 0.0f;
		if (!has_waves)
		{
			return {};
		}

		UploadParameters(cmd_buf, spectrum, get_wave_length(water), camera_position);
		TransformAlongX(cmd_buf);
		TransformAlongZ(cmd_buf);

		const WaveVariances variances = get_variances(spectrum);
		return {
			.longest_wave_number = has_large_waves ? spectrum.large_wave_number : spectrum.wind_wave_number,
			.drawn_slope_variance = variances.drawn_slope,
			.unseen_slope_variance = variances.unseen_slope,
		};
	}

	u32 WaveTiles::TileBufferIndex() const
	{
		return tile_buffer.Index();
	}

	void WaveTiles::CreateMissingResources()
	{
		const bool has_resources = tile_buffer.internal != nullptr;
		if (has_resources)
		{
			return;
		}

		constexpr u64 value_count = u64(gpu::wave_tile_count) * gpu::wave_tile_resolution * gpu::wave_tile_resolution;
		spectrum_buffer = lgx::Buffer(*ctx, sizeof(gpu::WaveSpectrum), lgx::BufferType::StorageBuffer);
		tile_buffer = lgx::Buffer(*ctx, gpu::wave_tile_count * sizeof(gpu::WaveTile), lgx::BufferType::StorageBuffer);
		transform_buffer = lgx::Buffer(*ctx, value_count * sizeof(gpu::WaveTransformValues), lgx::BufferType::StorageBuffer);

		const lgx::TextureDescription description{
			.width = gpu::wave_tile_resolution,
			.height = gpu::wave_tile_resolution,
			.format = lgx::TextureFormat::RGBA16Float,
			.mip_count = lgx::CalculateMipCount(gpu::wave_tile_resolution, gpu::wave_tile_resolution),
			.storage = true,
		};
		for (u32 tile = 0; tile < gpu::wave_tile_count; tile++)
		{
			offsets[tile] = lgx::Texture(*ctx, description);
			slopes[tile] = lgx::Texture(*ctx, description);
		}
	}

	static double get_share_in_tile(double position, double size)
	{
		return position / size - std::floor(position / size);
	}

	void WaveTiles::UploadParameters(lgx::CommandBuffer& cmd_buf, const gpu::WaveSpectrum& spectrum, float wave_length, const lma::vec3& camera_position)
	{
		/* Several of the longest waves fit in the first tile, so that they do not all look the same. The other sizes are no
		   whole numbers of times smaller, since the tiles would otherwise repeat themselves together. */
		constexpr float waves_in_first_tile = 8.0f;
		constexpr float size_ratio = 7.31f;

		/* A little less than the texels would allow, which keeps the shortest waves smooth */
		constexpr float most_waves_in_tile = 0.43f * gpu::wave_tile_resolution;

		std::array<gpu::WaveTile, gpu::wave_tile_count> tiles{};
		float size = waves_in_first_tile * wave_length;
		float smallest_wave_number = 0.0f;
		for (u32 i = 0; i < gpu::wave_tile_count; i++)
		{
			const float largest_wave_number = most_waves_in_tile * full_turn / size;
			tiles[i] = {
				.camera_position = {
					static_cast<float>(get_share_in_tile(camera_position.x(), size)),
					static_cast<float>(get_share_in_tile(camera_position.z(), size)),
				},
				.size = size,
				.smallest_wave_number = smallest_wave_number,
				.largest_wave_number = largest_wave_number,
				.offset_texture = offsets[i].Index(),
				.slope_texture = slopes[i].Index(),
			};
			smallest_wave_number = largest_wave_number;
			size /= size_ratio;
		}

		cmd_buf.Barrier(spectrum_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.Barrier(tile_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(&spectrum, sizeof(spectrum), spectrum_buffer);
		cmd_buf.ScheduleUpload(tiles.data(), sizeof(tiles), tile_buffer);
		cmd_buf.Barrier(spectrum_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(tile_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void WaveTiles::TransformAlongX(lgx::CommandBuffer& cmd_buf)
	{
		const gpu::WaveSpectrumConstants constants{
			.wave_spectrum_buffer = spectrum_buffer.Index(),
			.wave_tile_buffer = tile_buffer.Index(),
			.transform_buffer = transform_buffer.Index(),
		};
		cmd_buf.Barrier(transform_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
		cmd_buf.BindPipeline(spectrum_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch(gpu::wave_tile_resolution, gpu::wave_tile_count, 1);
		cmd_buf.Barrier(transform_buffer, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
	}

	void WaveTiles::TransformAlongZ(lgx::CommandBuffer& cmd_buf)
	{
		cmd_buf.BindPipeline(transform_pipeline.Get());
		for (u32 tile = 0; tile < gpu::wave_tile_count; tile++)
		{
			const gpu::WaveTransformConstants constants{
				.transform_buffer = transform_buffer.Index(),
				.tile = tile,
				.offset_image = offsets[tile].StorageIndex(),
				.slope_image = slopes[tile].StorageIndex(),
			};
			cmd_buf.Barrier(offsets[tile], lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
			cmd_buf.Barrier(slopes[tile], lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.Dispatch(gpu::wave_tile_resolution, 1, 1);
		}

		for (std::array<lgx::Texture, gpu::wave_tile_count>* const textures : { &offsets, &slopes })
		{
			for (lgx::Texture& texture : *textures)
			{
				cmd_buf.Barrier(texture, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::TransferDst);
				cmd_buf.GenerateMips(texture);
				cmd_buf.Barrier(texture, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
			}
		}
	}
}

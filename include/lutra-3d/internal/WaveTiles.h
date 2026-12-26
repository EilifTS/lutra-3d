#pragma once
#include <lutra-3d/Water.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <array>

namespace l3d
{
	/* The waves of a water, in textures that repeat themselves. Each has thousands of waves that are added up at once, with a
	   Fourier transform. They have different sizes, so that the pattern of all of them together hardly repeats itself. */
	class WaveTiles
	{
	public:
		WaveTiles(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation);

		/* What all waves of a water add up to */
		struct Totals
		{
			/* Of the longest waves, or 0 if there are none */
			float longest_wave_number{};

			/* Of the waves in the tiles, and of those that are too short to be in them */
			float drawn_slope_variance{};
			float unseen_slope_variance{};
		};

		/* Fills the textures for the time of the water, unless there are no waves */
		Totals Render(lgx::CommandBuffer& cmd_buf, const Water& water, const lma::vec3& camera_position);

		/* Of the buffer with every gpu::WaveTile. It exists once something was rendered. */
		u32 TileBufferIndex() const;

	private:
		void CreateMissingResources();
		void UploadParameters(lgx::CommandBuffer& cmd_buf, const gpu::WaveSpectrum& spectrum, float wave_length, const lma::vec3& camera_position);
		void TransformAlongX(lgx::CommandBuffer& cmd_buf);
		void TransformAlongZ(lgx::CommandBuffer& cmd_buf);

		lgx::GraphicsContext* ctx{};
		LazyComputePipeline spectrum_pipeline{};
		LazyComputePipeline transform_pipeline{};

		lgx::Buffer spectrum_buffer{};
		lgx::Buffer tile_buffer{};
		lgx::Buffer transform_buffer{};
		std::array<lgx::Texture, gpu::wave_tile_count> offsets{};
		std::array<lgx::Texture, gpu::wave_tile_count> slopes{};
	};
}

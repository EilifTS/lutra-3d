#pragma once
#include <lutra-3d/Water.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-3d/internal/WaveTiles.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Draws water over what is below it, which it bends, colors and hides. That takes a copy of the image. */
	class WaterSurface
	{
	public:
		WaterSurface(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, lgx::TextureFormat motion_format, PipelineCreation pipeline_creation);

		/* Has to be called for images of another size. The GPU has to be done with the last ones. */
		void RemoveRenderTargets();

		/* What the opaque things in the scene were drawn to, which the water is added to */
		struct Targets
		{
			lgx::RenderTarget& light;
			lgx::RenderTarget& motion;
			lgx::DepthStencilBuffer& depth;
		};

		/* The indices of what the shader reads */
		struct Inputs
		{
			u32 view_buffer{};
			u32 lighting_buffer{};
			u32 light_buffer{};
			u32 light_count{};

			/* From TemporalAntialiasing, whose images the waves are not blended with while they move */
			lma::vec2 jitter{};

			/* From ScreenReflections, or gpu::no_texture to only reflect the sky and the lights */
			u32 blurred_light_texture{};
			u32 normal_texture{};
			float reflection_distance{};
		};

		void Render(lgx::CommandBuffer& cmd_buf, const Water& water, const lma::vec3& camera_position, const Targets& targets, const Inputs& inputs);

	private:
		/* Most scenes have no water, so what only the water needs is created when there is some */
		void CreateMissingResources(lgx::CommandBuffer& cmd_buf, u32 width, u32 height);
		void UploadWater(lgx::CommandBuffer& cmd_buf, const Water& water, const WaveTiles::Totals& waves, const lma::vec3& camera_position, const lma::vec2& jitter);
		void CopyWhatIsBehind(lgx::CommandBuffer& cmd_buf, const Targets& targets);
		void DrawSurface(lgx::CommandBuffer& cmd_buf, const Targets& targets, const Inputs& inputs);

		lgx::GraphicsContext* ctx{};
		lgx::TextureFormat light_format{};
		LazyGraphicsPipeline copy_pipeline{};
		LazyGraphicsPipeline surface_pipeline{};
		WaveTiles wave_tiles;

		lgx::Buffer index_buffer{};
		lgx::Buffer water_buffer{};
		lgx::RenderTarget light_behind{};
		lgx::RenderTarget depth_behind{};

		/* Of the water */
		double time_of_last_image{};
	};
}

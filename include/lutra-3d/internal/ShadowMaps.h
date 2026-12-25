#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-3d/internal/View.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <array>

namespace l3d
{
	/* The shadows of the sun. Each cascade is a shadow map that covers a larger area around the camera than the one
	   before. */
	class ShadowMaps
	{
	public:
		ShadowMaps(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation);

		struct Cascades
		{
			std::array<gpu::View, gpu::cascade_count> views{};

			/* The width of a texel in the scene */
			lma::vec4 texel_sizes{};
		};

		/* What each shadow map covers. The last one reaches as far as the shadow distance. */
		static Cascades CreateCascades(const Camera& camera, const CameraRays& rays, const lma::vec3& direction_to_sun, float shadow_distance);

		/* The instances are drawn between these, with gpu::GeometryConstants and the pipeline for their material */
		void BeginRendering(lgx::CommandBuffer& cmd_buf, u32 cascade);
		void EndRendering(lgx::CommandBuffer& cmd_buf, u32 cascade);
		lgx::GraphicsPipeline& GetPipeline(bool is_cutout) { return (is_cutout ? cutout_pipeline : pipeline).Get(); }

		/* For the shaders that read the shadow maps */
		lma::uint4 GetIndices() const;

	private:
		LazyGraphicsPipeline pipeline{};
		LazyGraphicsPipeline cutout_pipeline{};
		std::array<lgx::DepthStencilBuffer, gpu::cascade_count> shadow_maps{};
	};
}

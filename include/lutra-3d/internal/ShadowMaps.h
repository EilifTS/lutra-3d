#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/internal/View.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/GraphicsPipeline.h>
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
		static constexpr u32 cascade_count = 4;

		explicit ShadowMaps(lgx::GraphicsContext& ctx);

		struct Cascades
		{
			std::array<GpuView, cascade_count> views{};

			/* The width of a texel in the scene */
			std::array<float, cascade_count> texel_sizes{};
		};

		/* What each shadow map covers. The last one reaches as far as the shadow distance. */
		static Cascades CreateCascades(const Camera& camera, const CameraRays& rays, const lma::vec3& direction_to_sun, float shadow_distance);

		/* The instances are drawn between these, with GeometryConstants and the pipeline for their material */
		void BeginRendering(lgx::CommandBuffer& cmd_buf, u32 cascade);
		void EndRendering(lgx::CommandBuffer& cmd_buf, u32 cascade);
		lgx::GraphicsPipeline& GetPipeline(bool is_cutout) { return is_cutout ? cutout_pipeline : pipeline; }

		/* For the shaders that read the shadow maps */
		std::array<u32, cascade_count> GetIndices() const;

	private:
		lgx::GraphicsPipeline pipeline{};
		lgx::GraphicsPipeline cutout_pipeline{};
		std::array<lgx::DepthStencilBuffer, cascade_count> shadow_maps{};
	};
}

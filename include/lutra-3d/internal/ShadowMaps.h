#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-3d/internal/View.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <array>

namespace l3d
{
	/* The shadow maps of the sun, and the pipelines for those of every light. Each cascade is a shadow map that covers a larger
	   area around the camera than the one before. */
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

		lgx::DepthStencilBuffer& GetCascade(u32 cascade) { return shadow_maps[cascade]; }

		/* The instances are drawn with gpu::GeometryConstants and the pipeline for their material */
		lgx::GraphicsPipeline& GetSunPipeline(bool is_cutout) { return (is_cutout ? sun_cutout_pipeline : sun_pipeline).Get(); }
		lgx::GraphicsPipeline& GetLocalLightPipeline(bool is_cutout) { return (is_cutout ? local_light_cutout_pipeline : local_light_pipeline).Get(); }

		/* The polygon particles are drawn with gpu::PolygonParticleConstants */
		lgx::GraphicsPipeline& GetSunParticlePipeline() { return sun_particle_pipeline.Get(); }
		lgx::GraphicsPipeline& GetLocalLightParticlePipeline() { return local_light_particle_pipeline.Get(); }

		/* For the shaders that read the shadow maps */
		lma::uint4 GetIndices() const;

	private:
		LazyGraphicsPipeline sun_pipeline{};
		LazyGraphicsPipeline sun_cutout_pipeline{};
		LazyGraphicsPipeline local_light_pipeline{};
		LazyGraphicsPipeline local_light_cutout_pipeline{};
		LazyGraphicsPipeline sun_particle_pipeline{};
		LazyGraphicsPipeline local_light_particle_pipeline{};
		std::array<lgx::DepthStencilBuffer, gpu::cascade_count> shadow_maps{};
	};
}

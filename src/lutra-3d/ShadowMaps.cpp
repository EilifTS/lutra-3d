#include <lutra-3d/internal/ShadowMaps.h>

#include "shaders/PolygonParticlesShadow.vs.h"
#include "shaders/PushConstants.h"
#include "shaders/ShadowMap.ps.h"
#include "shaders/ShadowMap.vs.h"
#include "shaders/ShadowMapCutout.ps.h"
#include "shaders/ShadowMapCutout.vs.h"

namespace l3d
{
	/* Both sides of a triangle cast shadows, whatever the material is, so that nothing shines through an open mesh. For the sun
	   the depth is clamped, to keep what is between it and the area that the shadow map covers. */
	static lgx::GraphicsPipelineInfo get_pipeline_info(lgx::ShaderCode vs_code, lgx::ShaderCode ps_code, bool is_depth_clamped, u32 push_constant_size = sizeof(gpu::GeometryConstants))
	{
		return {
			.vs_code = vs_code,
			.ps_code = ps_code,
			.ds_info = { .depth_enabled = true, .depth_clamp_enabled = is_depth_clamped },
			.color_formats = {},
			.push_constant_size = push_constant_size,
		};
	}

	ShadowMaps::ShadowMaps(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: sun_pipeline(ctx, get_pipeline_info(ShadowMap_vs, ShadowMap_ps, true), pipeline_creation)
		, sun_cutout_pipeline(ctx, get_pipeline_info(ShadowMapCutout_vs, ShadowMapCutout_ps, true), pipeline_creation)
		, local_light_pipeline(ctx, get_pipeline_info(ShadowMap_vs, ShadowMap_ps, false), pipeline_creation)
		, local_light_cutout_pipeline(ctx, get_pipeline_info(ShadowMapCutout_vs, ShadowMapCutout_ps, false), pipeline_creation)
		, sun_particle_pipeline(ctx, get_pipeline_info(PolygonParticlesShadow_vs, ShadowMap_ps, true, sizeof(gpu::PolygonParticleConstants)), pipeline_creation)
		, local_light_particle_pipeline(ctx, get_pipeline_info(PolygonParticlesShadow_vs, ShadowMap_ps, false, sizeof(gpu::PolygonParticleConstants)), pipeline_creation)
	{
		for (lgx::DepthStencilBuffer& shadow_map : shadow_maps)
		{
			shadow_map = lgx::DepthStencilBuffer(ctx, gpu::shadow_map_size, gpu::shadow_map_size, lgx::DepthStencilFormat::D32);
		}
	}

	ShadowMaps::Cascades ShadowMaps::CreateCascades(const Camera& camera, const CameraRays& rays, const lma::vec3& direction_to_sun, float shadow_distance)
	{
		constexpr float distance_ratio = 3.0f;
		Cascades cascades{};
		float distance = shadow_distance;
		for (u32 i = 0; i < gpu::cascade_count; i++)
		{
			const u32 cascade = gpu::cascade_count - 1 - i;
			const ShadowArea area = GetShadowArea(rays, distance);
			cascades.views[cascade] = CreateShadowView(camera, area, direction_to_sun);
			cascades.texel_sizes[cascade] = area.texel_size;
			distance /= distance_ratio;
		}
		return cascades;
	}

	lma::uint4 ShadowMaps::GetIndices() const
	{
		lma::uint4 indices{};
		for (u32 cascade = 0; cascade < gpu::cascade_count; cascade++)
		{
			indices[cascade] = shadow_maps[cascade].Index();
		}
		return indices;
	}
}

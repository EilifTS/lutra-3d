#include <lutra-3d/internal/ShadowMaps.h>

#include "shaders/PushConstants.h"
#include "shaders/ShadowMap.ps.h"
#include "shaders/ShadowMap.vs.h"
#include "shaders/ShadowMapCutout.ps.h"
#include "shaders/ShadowMapCutout.vs.h"

namespace l3d
{
	/* Both sides of a triangle cast shadows, whatever the material is, so that nothing shines through an open mesh. The
	   depth is clamped to keep what is between the sun and the area that the shadow map covers. */
	static lgx::GraphicsPipelineInfo get_pipeline_info(lgx::ShaderCode vs_code, lgx::ShaderCode ps_code)
	{
		return {
			.vs_code = vs_code,
			.ps_code = ps_code,
			.ds_info = { .depth_enabled = true, .depth_clamp_enabled = true },
			.color_formats = {},
			.push_constant_size = sizeof(gpu::GeometryConstants),
		};
	}

	ShadowMaps::ShadowMaps(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: pipeline(ctx, get_pipeline_info(ShadowMap_vs, ShadowMap_ps), pipeline_creation)
		, cutout_pipeline(ctx, get_pipeline_info(ShadowMapCutout_vs, ShadowMapCutout_ps), pipeline_creation)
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

	void ShadowMaps::BeginRendering(lgx::CommandBuffer& cmd_buf, u32 cascade)
	{
		lgx::DepthStencilBuffer& shadow_map = shadow_maps[cascade];
		cmd_buf.Barrier(shadow_map, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::DepthAttachment);
		cmd_buf.BeginRendering({
			.depth_target = { .view = shadow_map.DefaultView(), .clear_depth = 0.0f },
			.width = gpu::shadow_map_size,
			.height = gpu::shadow_map_size,
		});
	}

	void ShadowMaps::EndRendering(lgx::CommandBuffer& cmd_buf, u32 cascade)
	{
		cmd_buf.EndRendering();
		cmd_buf.Barrier(shadow_maps[cascade], lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::ShaderRead);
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

#include <lutra-3d/internal/ShadowMaps.h>

#include "GeometryConstants.h"
#include "shaders/ShadowMap.ps.h"
#include "shaders/ShadowMap.vs.h"
#include "shaders/ShadowMapCutout.ps.h"
#include "shaders/ShadowMapCutout.vs.h"

namespace l3d
{
	/* Both sides of a triangle cast shadows, whatever the material is, so that nothing shines through an open mesh. The
	   depth is clamped to keep what is between the sun and the area that the shadow map covers. */
	static lgx::GraphicsPipeline create_pipeline(lgx::GraphicsContext& ctx, lgx::ShaderCode vs_code, lgx::ShaderCode ps_code)
	{
		return lgx::GraphicsPipeline(ctx, {
			.vs_code = vs_code,
			.ps_code = ps_code,
			.ds_info = { .depth_enabled = true, .depth_clamp_enabled = true },
			.color_formats = {},
			.push_constant_size = sizeof(GeometryConstants),
		});
	}

	ShadowMaps::ShadowMaps(lgx::GraphicsContext& ctx)
		: pipeline(create_pipeline(ctx, ShadowMap_vs, ShadowMap_ps))
		, cutout_pipeline(create_pipeline(ctx, ShadowMapCutout_vs, ShadowMapCutout_ps))
	{
		for (lgx::DepthStencilBuffer& shadow_map : shadow_maps)
		{
			shadow_map = lgx::DepthStencilBuffer(ctx, shadow_map_size, shadow_map_size, lgx::DepthStencilFormat::D32);
		}
	}

	ShadowMaps::Cascades ShadowMaps::CreateCascades(const Camera& camera, const CameraRays& rays, const lma::vec3& direction_to_sun, float shadow_distance)
	{
		constexpr float distance_ratio = 3.0f;
		Cascades cascades{};
		float distance = shadow_distance;
		for (u32 i = 0; i < cascade_count; i++)
		{
			const u32 cascade = cascade_count - 1 - i;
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
			.width = shadow_map_size,
			.height = shadow_map_size,
		});
	}

	void ShadowMaps::EndRendering(lgx::CommandBuffer& cmd_buf, u32 cascade)
	{
		cmd_buf.EndRendering();
		cmd_buf.Barrier(shadow_maps[cascade], lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::ShaderRead);
	}

	std::array<u32, ShadowMaps::cascade_count> ShadowMaps::GetIndices() const
	{
		std::array<u32, cascade_count> indices{};
		for (u32 cascade = 0; cascade < cascade_count; cascade++)
		{
			indices[cascade] = shadow_maps[cascade].Index();
		}
		return indices;
	}
}

#include <lutra-3d/internal/LocalShadows.h>
#include <lutra-3d/internal/View.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace l3d
{
	using LightViews = std::array<gpu::View, gpu::cube_side_count>;

	static constexpr u64 initial_light_count = 1 << 4;

	LocalShadows::LocalShadows(lgx::GraphicsContext& ctx)
		: view_buffer(ctx, initial_light_count * sizeof(LightViews), lgx::ResourceUsage::ShaderRead)
	{
	}

	/* How far to the sides a view has to reach for the wanted reach to stay inside of the border */
	static float add_border(float reach, u32 shadow_map_size)
	{
		const float size = static_cast<float>(shadow_map_size);
		return reach * size / (size - 2.0f * gpu::shadow_map_border);
	}

	static LightViews create_views(const gpu::LocalLight& light, std::span<const lgx::DepthStencilBuffer> shadow_maps)
	{
		LightViews views{};
		if (light.shadow_view_count == 1)
		{
			const float outer_cosine = -light.cone_offset / light.cone_scale;
			const float outer_tangent = std::sqrt(1.0f - outer_cosine * outer_cosine) / outer_cosine;
			const LightView view{
				.direction = light.direction,
				.reach = add_border(outer_tangent, gpu::cone_shadow_map_size),
				.start = light.shadow_start,
				.range = light.range,
			};
			views[0] = CreateLightView(light.position, view, shadow_maps[0].Index());
			return views;
		}

		/* In the order of GetCubeSide in LocalShadow.hlsli */
		const std::array<lma::vec3, gpu::cube_side_count> directions = { {
			{ 1.0f, 0.0f, 0.0f },
			{ -1.0f, 0.0f, 0.0f },
			{ 0.0f, 1.0f, 0.0f },
			{ 0.0f, -1.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f },
			{ 0.0f, 0.0f, -1.0f },
		} };
		for (u32 side = 0; side < gpu::cube_side_count; side++)
		{
			const LightView view{
				.direction = directions[side],
				.reach = add_border(1.0f, gpu::cube_shadow_map_size),
				.start = light.shadow_start,
				.range = light.range,
			};
			views[side] = CreateLightView(light.position, view, shadow_maps[side].Index());
		}
		return views;
	}

	void LocalShadows::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, const SlotMap<LightTag, gpu::LocalLight>& scene_lights, std::span<const u32> changed_lights)
	{
		lights.resize(scene_lights.SlotCount());
		u32 needed_light_count = 0;
		for (const u32 index : changed_lights)
		{
			const gpu::LocalLight* const light = scene_lights.Find(index);
			const u32 shadow_map_count = light != nullptr ? light->shadow_view_count : 0;
			SetShadowMapCount(ctx, lights[index].shadow_maps, shadow_map_count);
			if (shadow_map_count > 0)
			{
				lights[index].position = light->position;
				lights[index].range = light->range;
				needed_light_count = std::max(needed_light_count, index + 1);
			}
		}

		if (needed_light_count == 0)
		{
			return;
		}

		view_buffer.BeginWrites(ctx, cmd_buf, retired, needed_light_count * sizeof(LightViews));
		for (const u32 index : changed_lights)
		{
			if (!lights[index].shadow_maps.empty())
			{
				const LightViews views = create_views(*scene_lights.Find(index), lights[index].shadow_maps);
				view_buffer.Write(cmd_buf, views.data(), sizeof(views), index * sizeof(views));
			}
		}
		view_buffer.EndWrites(cmd_buf);
	}

	void LocalShadows::SetShadowMapCount(lgx::GraphicsContext& ctx, std::vector<lgx::DepthStencilBuffer>& shadow_maps, u32 count)
	{
		if (shadow_maps.size() == count)
		{
			return;
		}

		if (!shadow_maps.empty())
		{
			(shadow_maps.size() == 1 ? free_cones : free_cubes).push_back(std::exchange(shadow_maps, {}));
		}
		if (count == 0)
		{
			return;
		}

		auto& free_shadow_maps = count == 1 ? free_cones : free_cubes;
		if (!free_shadow_maps.empty())
		{
			shadow_maps = std::move(free_shadow_maps.back());
			free_shadow_maps.pop_back();
			return;
		}

		const u32 size = count == 1 ? gpu::cone_shadow_map_size : gpu::cube_shadow_map_size;
		for (u32 i = 0; i < count; i++)
		{
			shadow_maps.emplace_back(ctx, size, size, lgx::DepthStencilFormat::D32);
		}
	}
}

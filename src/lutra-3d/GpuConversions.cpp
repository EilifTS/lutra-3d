#include <lutra-3d/internal/GpuConversions.h>
#include <lutra-3d/internal/FatalError.h>
#include <algorithm>
#include <cmath>

namespace l3d
{
	template <typename LightType>
	static void require_valid_reach(const LightType& light)
	{
		Require(light.range > 0.0f, "The range of a light has to be more than 0");
		Require(!light.casts_shadows || (light.shadow_start > 0.0f && light.shadow_start < light.range), "The shadows of a light have to start between it and its range");
	}

	gpu::LocalLight CreateGpuLight(const PointLight& light)
	{
		require_valid_reach(light);

		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_offset = 1.0f,
			.shadow_view_count = light.casts_shadows ? gpu::cube_side_count : 0,
			.shadow_start = light.shadow_start,
		};
	}

	gpu::LocalLight CreateGpuLight(const SpotLight& light)
	{
		constexpr float largest_angle = 90.01f;
		require_valid_reach(light);
		Require(light.inner_angle.angle <= light.outer_angle.angle, "The inner angle of a spot light is larger than the outer one");
		Require(light.outer_angle.ToDegrees() <= largest_angle, "The outer angle of a spot light is more than 90 degrees");

		constexpr float smallest_cosine_difference = 1e-4f;
		const float inner_cosine = std::cos(light.inner_angle.ToRadians());
		const float outer_cosine = std::cos(light.outer_angle.ToRadians());

		/* The texels of a single shadow map would get too large in the middle of a wider cone */
		constexpr float widest_single_view = 60.01f;
		const u32 view_count = light.outer_angle.ToDegrees() <= widest_single_view ? 1 : gpu::cube_side_count;

		const float cone_scale = 1.0f / std::max(inner_cosine - outer_cosine, smallest_cosine_difference);
		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_scale = cone_scale,
			.direction = light.direction.GetNormalized(),
			.cone_offset = -outer_cosine * cone_scale,
			.shadow_view_count = light.casts_shadows ? view_count : 0,
			.shadow_start = light.shadow_start,
		};
	}
}

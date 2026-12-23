#include <lutra-3d/internal/View.h>
#include <algorithm>
#include <cmath>

namespace l3d
{
	static_assert(sizeof(GpuView) == 80);

	/* As in SunShadow.hlsli */
	static constexpr u32 shadow_map_border = 8;

	static lma::vec3 column(const lma::mat4& matrix, int index)
	{
		return { matrix[index], matrix[4 + index], matrix[8 + index] };
	}

	CameraRays GetCameraRays(const Camera& camera, float aspect_ratio)
	{
		const lma::mat4 rotation = camera.rotation.ToMat4();
		const float half_height = std::tan(0.5f * camera.vertical_field_of_view.ToRadians());
		return {
			.forward = -column(rotation, 2),
			.right = column(rotation, 0) * (half_height * aspect_ratio),
			.down = -column(rotation, 1) * half_height,
		};
	}

	GpuView CreateCameraView(const Camera& camera, const CameraRays& rays, const lma::vec2& offset)
	{
		const lma::vec3 clip_x = rays.right / lma::vec3::Dot(rays.right, rays.right) + rays.forward * offset.x();
		const lma::vec3 clip_y = rays.down / lma::vec3::Dot(rays.down, rays.down) + rays.forward * offset.y();
		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), 0.0f,
				clip_y.x(), clip_y.y(), clip_y.z(), 0.0f,
				0.0f, 0.0f, 0.0f, camera.near_plane,
				rays.forward.x(), rays.forward.y(), rays.forward.z(), 0.0f,
			},
			.camera_position = { camera.position, 0.0f },
		};
	}

	ShadowArea GetShadowArea(const CameraRays& rays, float distance)
	{
		/* The smallest sphere around a pyramid touches its top and the corners of its base, or only the corners if the
		   pyramid is wide */
		const float corner_distance_squared = lma::vec3::Dot(rays.right, rays.right) + lma::vec3::Dot(rays.down, rays.down);
		const float center_distance = std::min(0.5f * (1.0f + corner_distance_squared), 1.0f);
		const float radius = std::max(center_distance, std::sqrt(corner_distance_squared));
		return {
			.center = rays.forward * (center_distance * distance),
			.texel_size = 2.0f * radius * distance / static_cast<float>(shadow_map_size - 2 * shadow_map_border),
		};
	}

	/* The closest offset to a wanted one from the camera, where the texels are at the same places in the scene as they were
	   for the last position of the camera. Doubles keep it exact far away from the origin. */
	static float snap_to_texels(const lma::vec3& axis, const lma::vec3& camera_position, float wanted_offset, float texel_size)
	{
		double camera_offset = 0.0;
		for (int i = 0; i < 3; i++)
		{
			camera_offset += static_cast<double>(axis[i]) * camera_position[i];
		}
		const double snapped_offset = std::round((camera_offset + wanted_offset) / texel_size) * texel_size;
		return static_cast<float>(snapped_offset - camera_offset);
	}

	GpuView CreateShadowView(const Camera& camera, const ShadowArea& area, const lma::vec3& direction_to_sun)
	{
		const bool is_sun_near_zenith = std::abs(direction_to_sun.y()) > 0.9f;
		const lma::vec3 other_direction = is_sun_near_zenith ? lma::vec3(1.0f, 0.0f, 0.0f) : lma::vec3(0.0f, 1.0f, 0.0f);
		const lma::vec3 right = lma::vec3::Cross(other_direction, direction_to_sun).GetNormalized();
		const lma::vec3 up = lma::vec3::Cross(direction_to_sun, right);

		const float half_size = 0.5f * static_cast<float>(shadow_map_size) * area.texel_size;
		const float center_x = snap_to_texels(right, camera.position, lma::vec3::Dot(right, area.center), area.texel_size);
		const float center_y = snap_to_texels(up, camera.position, lma::vec3::Dot(up, area.center), area.texel_size);
		const float center_z = lma::vec3::Dot(direction_to_sun, area.center);

		const lma::vec3 clip_x = right / half_size;
		const lma::vec3 clip_y = up / half_size;
		const lma::vec3 clip_z = direction_to_sun / (2.0f * half_size);
		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), -center_x / half_size,
				clip_y.x(), clip_y.y(), clip_y.z(), -center_y / half_size,
				clip_z.x(), clip_z.y(), clip_z.z(), 0.5f - center_z / (2.0f * half_size),
				0.0f, 0.0f, 0.0f, 1.0f,
			},
			.camera_position = { camera.position, 0.0f },
		};
	}
}

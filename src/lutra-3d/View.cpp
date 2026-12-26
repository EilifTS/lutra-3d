#include <lutra-3d/internal/View.h>
#include <algorithm>
#include <cmath>

namespace l3d
{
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

	gpu::View CreateCameraView(const Camera& camera, const CameraRays& rays, const lma::vec2& offset)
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
			.camera_position = camera.position,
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
			.texel_size = 2.0f * radius * distance / static_cast<float>(gpu::shadow_map_size - 2 * gpu::shadow_map_border),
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

	/* Any direction that is perpendicular to the given one, always the same for each */
	static lma::vec3 get_perpendicular(const lma::vec3& direction)
	{
		const bool is_nearly_vertical = std::abs(direction.y()) > 0.9f;
		const lma::vec3 other_direction = is_nearly_vertical ? lma::vec3(1.0f, 0.0f, 0.0f) : lma::vec3(0.0f, 1.0f, 0.0f);
		return lma::vec3::Cross(other_direction, direction).GetNormalized();
	}

	gpu::View CreateShadowView(const Camera& camera, const ShadowArea& area, const lma::vec3& direction_to_sun)
	{
		const lma::vec3 right = get_perpendicular(direction_to_sun);
		const lma::vec3 up = lma::vec3::Cross(direction_to_sun, right);

		const float half_size = 0.5f * static_cast<float>(gpu::shadow_map_size) * area.texel_size;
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
			.camera_position = camera.position,
		};
	}

	gpu::View CreateLightView(const lma::vec3& light_position, const LightView& light_view, u32 shadow_map)
	{
		const lma::vec3& forward = light_view.direction;
		const lma::vec3 right = get_perpendicular(forward);
		const lma::vec3 up = lma::vec3::Cross(forward, right);

		const lma::vec3 clip_x = right / light_view.reach;
		const lma::vec3 clip_y = up / light_view.reach;
		const float depth_at_infinity = -light_view.start / (light_view.range - light_view.start);
		const lma::vec3 clip_z = forward * depth_at_infinity;
		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), 0.0f,
				clip_y.x(), clip_y.y(), clip_y.z(), 0.0f,
				clip_z.x(), clip_z.y(), clip_z.z(), -depth_at_infinity * light_view.range,
				forward.x(), forward.y(), forward.z(), 0.0f,
			},
			.camera_position = light_position,
			.shadow_map = shadow_map,
		};
	}

	bool MayBeInView(const gpu::View& camera_view, const lma::vec3& center, float radius)
	{
		const lma::vec3 relative_center = center - camera_view.camera_position;
		const auto get_row = [&camera_view](int row)
		{
			const int first = 4 * row;
			return lma::vec3(camera_view.clip_from_relative[first], camera_view.clip_from_relative[first + 1], camera_view.clip_from_relative[first + 2]);
		};
		const lma::vec3 forward = get_row(3);

		/* The planes at the sides of the view go through the camera. What is behind it is outside of one of them, or around
		   the camera. */
		for (const lma::vec3& plane : { forward + get_row(0), forward - get_row(0), forward + get_row(1), forward - get_row(1) })
		{
			if (lma::vec3::Dot(plane, relative_center) < -radius * std::sqrt(lma::vec3::Dot(plane, plane)))
			{
				return false;
			}
		}
		return true;
	}
}

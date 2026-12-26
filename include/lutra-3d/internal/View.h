#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* The rays go to one unit in front of the camera: to the middle of the image, and from there to its edges */
	struct CameraRays
	{
		lma::vec3 forward{};
		lma::vec3 right{};
		lma::vec3 down{};
	};
	CameraRays GetCameraRays(const Camera& camera, float aspect_ratio);

	/* The depth is the near plane divided by the distance, which goes from 1 to 0 at an infinite distance. That spreads
	   the precision of floats evenly over the distances. The offset moves the image, where one is half of its size. */
	gpu::View CreateCameraView(const Camera& camera, const CameraRays& rays, const lma::vec2& offset);

	/* What a shadow map covers, relative to the camera */
	struct ShadowArea
	{
		lma::vec3 center{};
		float texel_size{};
	};

	/* Around everything that the camera sees up to a distance. The size does not change when the camera turns, which would
	   make the edges of the shadows flicker. */
	ShadowArea GetShadowArea(const CameraRays& rays, float distance);

	/* Looks along the sunlight. The depth goes from 1 on the side of the sun to 0 on the other. */
	gpu::View CreateShadowView(const Camera& camera, const ShadowArea& area, const lma::vec3& direction_to_sun);

	/* What a local light sees in one direction, up to an angle whose tangent is the reach. The positions are relative to the
	   light. The depth goes from 1 at the start to 0 at the range, and is about the start divided by the distance. */
	struct LightView
	{
		lma::vec3 direction{};
		float reach{};
		float start{};
		float range{};
	};
	gpu::View CreateLightView(const lma::vec3& light_position, const LightView& light_view, u32 shadow_map);

	/* Whether any of a sphere may be in the view of a camera. It misses some spheres near the corners of the view, but never
	   one that is seen. */
	bool MayBeInView(const gpu::View& camera_view, const lma::vec3& center, float radius);
}

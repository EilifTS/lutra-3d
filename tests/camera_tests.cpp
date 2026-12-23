#include <gtest/gtest.h>
#include <lutra-3d/Camera.h>
#include "VectorComparison.h"

namespace
{
	struct CameraAxes
	{
		lma::vec3 right{};
		lma::vec3 up{};
		lma::vec3 forward{};
	};

	CameraAxes GetAxes(const l3d::Camera& camera)
	{
		const lma::mat4 rotation = camera.rotation.ToMat4();
		return {
			.right = TransformPosition(rotation, { 1.0f, 0.0f, 0.0f }),
			.up = TransformPosition(rotation, { 0.0f, 1.0f, 0.0f }),
			.forward = TransformPosition(rotation, { 0.0f, 0.0f, -1.0f }),
		};
	}
}

TEST(Camera, LookAt_PointsForwardAtTheTarget_WithALevelHorizon)
{
	l3d::Camera camera{ .position = { 1.0f, 5.0f, 2.0f } };
	const lma::vec3 target{ -3.0f, 2.0f, 6.0f };

	camera.LookAt(target);

	const CameraAxes axes = GetAxes(camera);
	ExpectNear(axes.forward, (target - camera.position).GetNormalized());
	EXPECT_NEAR(axes.right.y(), 0.0f, 1e-5f);
	EXPECT_GT(axes.up.y(), 0.0f);
}

TEST(Camera, LookAt_StraightDown_PointsDown)
{
	l3d::Camera camera{ .position = { 0.0f, 5.0f, 0.0f } };

	camera.LookAt({ 0.0f, 0.0f, 0.0f });

	ExpectNear(GetAxes(camera).forward, { 0.0f, -1.0f, 0.0f });
}

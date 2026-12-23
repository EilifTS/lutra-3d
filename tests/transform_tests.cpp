#include <gtest/gtest.h>
#include <lutra-3d/Transform.h>
#include "VectorComparison.h"

static constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);

TEST(Transform, ToMatrix_ByDefault_ChangesNothing)
{
	ExpectNear(TransformPosition(l3d::Transform{}.ToMatrix(), { 1.0f, 2.0f, 3.0f }), { 1.0f, 2.0f, 3.0f });
}

TEST(Transform, ToMatrix_ScalesThenRotatesThenMoves)
{
	const l3d::Transform transform{
		.position = { 10.0f, 20.0f, 30.0f },
		.rotation = lma::quat::RotationZ(quarter_turn),
		.scale = { 2.0f, 3.0f, 4.0f },
	};

	/* (2, 3, 4) after the scale, and (-3, 2, 4) after the rotation, which takes x to y */
	ExpectNear(TransformPosition(transform.ToMatrix(), { 1.0f, 1.0f, 1.0f }), { 7.0f, 22.0f, 34.0f });
}

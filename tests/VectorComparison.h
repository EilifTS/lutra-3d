#pragma once
#include <gtest/gtest.h>
#include <lutra-math/Matrix.h>
#include <lutra-math/Vector.h>

inline void ExpectNear(const lma::vec3& actual, const lma::vec3& expected, float tolerance = 1e-5f)
{
	EXPECT_NEAR(actual.x(), expected.x(), tolerance);
	EXPECT_NEAR(actual.y(), expected.y(), tolerance);
	EXPECT_NEAR(actual.z(), expected.z(), tolerance);
}

inline lma::vec3 TransformPosition(const lma::mat4& matrix, const lma::vec3& position)
{
	lma::vec3 transformed{};
	for (int row = 0; row < 3; row++)
	{
		transformed[row] = matrix[4 * row] * position.x() + matrix[4 * row + 1] * position.y() + matrix[4 * row + 2] * position.z() + matrix[4 * row + 3];
	}
	return transformed;
}

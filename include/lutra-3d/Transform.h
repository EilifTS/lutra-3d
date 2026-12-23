#pragma once
#include <lutra-math/Matrix.h>
#include <lutra-math/Quaternion.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Scales, then rotates, then moves. Lutra3D uses the axes of glTF: right-handed, with y up. */
	struct Transform
	{
		lma::vec3 position{};
		lma::quat rotation{};
		lma::vec3 scale{ 1.0f, 1.0f, 1.0f };

		/* Goes in front of column vectors, like the other matrices of LutraMath */
		lma::mat4 ToMatrix() const;
	};
}

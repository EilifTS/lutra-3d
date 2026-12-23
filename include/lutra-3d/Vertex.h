#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	struct Vertex
	{
		lma::vec3 position{};

		/* Has to have a length of 1 */
		lma::vec3 normal{};

		/* From the top left of a texture at (0, 0) to the bottom right at (1, 1) */
		lma::vec2 texture_coordinates{};
	};
}

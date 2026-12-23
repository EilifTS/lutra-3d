#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	struct Vertex
	{
		lma::vec3 position{};

		/* Has to have a length of 1 */
		lma::vec3 normal{};
	};
}

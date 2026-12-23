#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	/* The metallic-roughness material of glTF. Colors are linear. */
	struct Material
	{
		lma::vec3 base_color{ 1.0f, 1.0f, 1.0f };

		/* 1 for metals and 0 for everything else */
		float metallic{ 0.0f };

		/* From a mirror at 0 to matte at 1 */
		float roughness{ 0.5f };
	};
}

#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	struct Sun
	{
		/* The direction that the light travels in, of any length */
		lma::vec3 direction{ -0.4f, -1.0f, -0.6f };

		/* How much light reaches a surface that faces the sun. A white surface reflects it with this divided by pi. */
		lma::vec3 illuminance{ 3.0f, 2.8f, 2.5f };
	};

	struct Lighting
	{
		Sun sun{};

		/* The light that comes from every direction, which is also what is seen behind the objects */
		lma::vec3 sky_color{ 0.4f, 0.55f, 0.75f };
	};
}

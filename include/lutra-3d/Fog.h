#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Haze or mist, which gets its light from the sun and the sky. It is the same everywhere up to a height, and gets thinner
	   above it. Nothing casts shadows in it, and lamps do not light it. */
	struct Fog
	{
		/* How far one can see in it, where only 2% of the light from something is left */
		float visibility{ 500.0f };

		/* Where the fog starts to get thinner */
		float height{ 0.0f };

		/* How much further up there is about a third of it left, and then a ninth after twice as much. A few units make a mist
		   that lies on the ground. It is infinite for fog that is the same at every height. */
		float thickness{ 50.0f };

		/* The share of the light that it sends on, which is lower for smoke and smog. The rest is lost. */
		lma::vec3 color{ 1.0f, 1.0f, 1.0f };
	};
}

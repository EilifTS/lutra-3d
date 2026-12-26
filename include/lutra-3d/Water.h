#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	/* A sea or lakes, whose surface is at the same height everywhere in the scene and has no end. It is seen from above, and
	   not at all from below. The unit of length is a meter, which decides how fast the waves are. */
	struct Water
	{
		/* Where the surface would be without waves */
		float height{ 0.0f };

		/* The waves move with this, which is in seconds */
		double time{ 0.0 };

		/* Where the wind blows to along x and z, of any length. Most of the waves go in about this direction. */
		lma::vec2 wind_direction{ 1.0f, 0.5f };

		/* From the bottoms to the tops of the large waves. Zero makes the surface flat. */
		float wave_height{ 0.3f };

		/* From one top to the next of the longest waves, which are also the highest and fastest. There are shorter ones too,
		   down to less than a hundredth of it. More than a tenth of it is unusually high for waves. */
		float wave_length{ 20.0f };

		/* The share of each color that is lost per meter, for small amounts. This is why deep water is blue. */
		lma::vec3 absorption{ 0.3f, 0.07f, 0.04f };

		/* The same for what is sent in all other directions. It is what can be seen of the water itself, and makes it murky. */
		lma::vec3 scattering{ 0.01f, 0.025f, 0.03f };
	};
}

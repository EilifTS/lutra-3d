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

		/* In meters per second. It makes waves that are shorter than a fifth of wave_length, down to small ripples. A breeze has
		   about 5 and a storm more than 20. Without wind there are only the large waves, which are smooth like the swell after a
		   storm. The surface is flat if wave_height is zero too. */
		float wind_speed{ 5.0f };

		/* From the bottoms to the tops of the large waves, which can come from somewhere else than the wind here. Strong wind
		   makes them a little higher if this is small. */
		float wave_height{ 0.3f };

		/* From one top to the next of the largest waves. More than a tenth of it is unusually high for waves. Unlike the other
		   settings, a change of this makes all waves jump to other places. */
		float wave_length{ 20.0f };

		/* The share of each color that is lost per meter, for small amounts. This is why deep water is blue. */
		lma::vec3 absorption{ 0.3f, 0.07f, 0.04f };

		/* The same for what is sent in all other directions. It is what can be seen of the water itself, and makes it murky. */
		lma::vec3 scattering{ 0.01f, 0.025f, 0.03f };
	};
}

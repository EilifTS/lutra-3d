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

		/* How far from the camera there are shadows, which get blurrier the longer this is. Zero turns them off. */
		float shadow_distance{ 100.0f };
	};

	/* The light that comes from every direction, which is also what is seen behind the objects. It goes smoothly from one
	   color to the next. */
	struct Sky
	{
		/* Straight up */
		lma::vec3 zenith{ 0.26f, 0.42f, 0.7f };
		lma::vec3 horizon{ 0.6f, 0.7f, 0.85f };

		/* Everything below the horizon */
		lma::vec3 ground{ 0.22f, 0.2f, 0.18f };

		/* The same color in every direction */
		static Sky Uniform(const lma::vec3& color) { return { .zenith = color, .horizon = color, .ground = color }; }
	};

	struct Lighting
	{
		Sun sun{};
		Sky sky{};
	};
}

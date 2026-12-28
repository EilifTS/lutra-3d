#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Bends the instances whose Material::sway is more than 0. They lean with the wind, in gusts that move across the scene.
	   The unit of length is a meter. The water has a wind of its own. */
	struct Wind
	{
		/* Where it blows to along x and z, of any length. The gusts turn with it around the origin of the scene, so change it
		   slowly. */
		lma::vec2 direction{ 1.0f, 0.5f };

		/* In meters per second. A breeze has about 5 and a storm more than 20. */
		float speed{ 5.0f };

		/* The gusts move with this, which is in seconds */
		double time{ 0.0 };
	};
}

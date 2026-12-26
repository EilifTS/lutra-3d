#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* What many particles have in common */
	struct ParticleLook
	{
		/* Its colors are multiplied with those of the particle, and its alpha decides the shape. Without one the particle is a
		   round spot with a soft edge. */
		TextureHandle texture{};

		/* The texture can have an animation in it, whose frames are next to each other in rows from the top left */
		u32 columns{ 1 };
		u32 rows{ 1 };

		/* How far in front of other things and of the camera it fades out, compared to the size of the particle. It hides the
		   edge where the particle goes into the ground, which is a hard one at zero. */
		float softness{ 0.5f };
	};

	/* A square that always faces the camera, for things like smoke, sparks and rain */
	struct Particle
	{
		/* Of the middle */
		lma::vec3 position{};

		/* The length of each side */
		float size{ 1.0f };

		/* Makes it longer by this along its direction, which is where the top of the texture then points. For a streak this is
		   how far the particle moves while the picture is taken. */
		lma::vec3 stretch{};

		/* Counterclockwise, in radians. It has no effect on a particle that is stretched. */
		float turn{};

		/* The share of the light that it reflects */
		lma::vec3 color{ 1.0f, 1.0f, 1.0f };

		/* From only its own light at 0 to hiding what is behind it at 1 */
		float opacity{ 1.0f };

		/* Light that it gives off itself, whatever the opacity is. It is not limited to 1, and does not light other things. */
		lma::vec3 emissive{};

		/* Of the animation in the texture, from 0 to the last one. Between two whole numbers both are mixed. */
		float frame{};

		/* The default is that of ParticleLook */
		ParticleLookHandle look{};
	};
}

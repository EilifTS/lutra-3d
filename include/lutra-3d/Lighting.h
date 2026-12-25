#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-math/Angle.h>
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

		/* Corners and creases get and reflect less of this light, since what is around them hides a part of the sky. This is how
		   far apart things can be to do that. Only what is in the image counts. Zero turns it off, which saves time. */
		float occlusion_distance{ 0.5f };

		/* An image of everything around the scene, from Scene::AddEnvironment, which replaces the colors. It is infinitely far
		   away. A sun in it lights the scene without shadows, so it is better to have either that or the Sun. */
		EnvironmentHandle environment{};

		/* What the light from the environment is multiplied by */
		float environment_brightness{ 1.0f };

		/* Turns the environment counterclockwise, as seen from above */
		lma::Angle environment_turn{};

		/* The same color in every direction */
		static Sky Uniform(const lma::vec3& color) { return { .zenith = color, .horizon = color, .ground = color }; }
	};

	/* Shines in every direction. It does not cast shadows, so it also lights what is behind something else. */
	struct PointLight
	{
		lma::vec3 position{};

		/* How much light reaches a surface that faces it from one unit away, in the same unit as Sun::illuminance. Twice as
		   far away there is a quarter of it. */
		lma::vec3 intensity{ 1.0f, 1.0f, 1.0f };

		/* The light fades out towards this distance, and there is none beyond it */
		float range{ 10.0f };
	};

	/* Shines in a cone, and is otherwise like a PointLight */
	struct SpotLight
	{
		lma::vec3 position{};

		/* Of any length */
		lma::vec3 direction{ 0.0f, -1.0f, 0.0f };

		lma::vec3 intensity{ 1.0f, 1.0f, 1.0f };
		float range{ 10.0f };

		/* From the direction to where the light starts to fade, and to where there is none. At most 90 degrees. */
		lma::Angle inner_angle{ lma::Angle::FromDegrees(25.0f) };
		lma::Angle outer_angle{ lma::Angle::FromDegrees(35.0f) };
	};

	/* What lights a whole scene */
	struct Lighting
	{
		Sun sun{};
		Sky sky{};
	};
}

#pragma once
#include <lutra-math/Angle.h>
#include <lutra-math/Quaternion.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Changes the colors of the whole image, to give it a mood. All of these are 1 to leave them as they are. */
	struct ColorGrading
	{
		/* What each color is multiplied by. More red than blue is warmer, and less of it is colder. */
		lma::vec3 tint{ 1.0f, 1.0f, 1.0f };

		/* More makes what is brighter than middle grey even brighter, and the rest darker. It has to be more than 0. */
		float contrast{ 1.0f };

		/* How strong the colors are, where 0 is black and white */
		float saturation{ 1.0f };
	};

	/* Looks along the negative z axis with y up when it is not rotated, like the cameras of glTF. It sees everything
	   that is further away than the near plane, without a far plane. */
	struct Camera
	{
		lma::vec3 position{};
		lma::quat rotation{};
		lma::Angle vertical_field_of_view{ lma::Angle::FromDegrees(60.0f) };
		float near_plane{ 0.1f };

		/* What the light is multiplied by before it is turned into colors for the screen */
		float exposure{ 1.0f };

		/* How much of the light the lens spreads around, from 0 to 1. It makes bright things glow, for which 0.05 is a good
		   start. There is none by default, which saves time. */
		float bloom{ 0.0f };

		ColorGrading color_grading{};

		/* Rotates the camera towards a position, while keeping the horizon level */
		void LookAt(const lma::vec3& target);
	};
}

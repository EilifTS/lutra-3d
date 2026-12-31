#pragma once
#include <lutra-math/Vector.h>

namespace l3d
{
	/* One pixel wide, for what is not a part of the scene itself, such as the shapes of a physics engine or the marks of an
	   editor */
	struct Line
	{
		lma::vec3 start{};
		lma::vec3 end{};

		/* From 0 to 1. It is seen as it is, without the light, the exposure and the color grading. */
		lma::vec3 color{ 1.0f, 1.0f, 1.0f };
	};
}

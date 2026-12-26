#pragma once

namespace l3d
{
	/* How a material lets through what is behind it. Other than an alpha_cutoff, this can be partial. */
	enum class Transparency
	{
		None,

		/* All of it fades with the opacity, also its reflections and the light that it gives off. For smoke, soft edges and what
		   appears or disappears. It is what glTF calls blending. */
		Fade,

		/* Only the color fades with the opacity, while the reflections stay as strong. For glass, water and plastic film. */
		Glass,
	};
}

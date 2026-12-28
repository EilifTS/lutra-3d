#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Transparency.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* The metallic-roughness material of glTF. Colors are linear.

	   Every texture is optional, and is multiplied with the value next to it. */
	struct Material
	{
		lma::vec3 base_color{ 1.0f, 1.0f, 1.0f };
		TextureHandle base_color_texture{};

		/* 1 for metals and 0 for everything else */
		float metallic{ 0.0f };

		/* From a mirror at 0 to matte at 1 */
		float roughness{ 0.5f };

		/* Roughness in green and metallic in blue */
		TextureHandle metallic_roughness_texture{};

		/* The direction of the surface, with red to the right in the texture, green up, and blue out of the surface */
		TextureHandle normal_texture{};
		float normal_scale{ 1.0f };

		/* Lights every triangle as if it is flat, for low-poly models. The normals of the vertices then have no effect, so
		   triangles can share vertices without looking smooth. It also stays right when joints bend the mesh. */
		bool flat_shading{ false };

		/* How much of the sky reaches the surface, in red. It has no effect at a strength of 0. */
		TextureHandle occlusion_texture{};
		float occlusion_strength{ 1.0f };

		/* Light that the surface gives off itself. It is not limited to 1, and does not light other surfaces. */
		lma::vec3 emissive{};
		TextureHandle emissive_texture{};

		/* Leaves out the parts where the alpha of the base color texture is lower than this, such as around leaves. Keep
		   it at 0 for everything else, which is faster to draw. */
		float alpha_cutoff{ 0.0f };

		/* Transparent things are drawn from back to front, sorted by their middle. So those that go through each other, or are
		   much larger than what is near them, can look wrong. They take longer to draw, and cast no shadows. */
		Transparency transparency{ Transparency::None };

		/* From invisible at 0 to nothing shining through at 1, times the alpha of the base color texture. It has no effect
		   without transparency. */
		float opacity{ 1.0f };

		/* Also shows the back of triangles */
		bool double_sided{ false };

		/* How many meters the strongest gusts of a wind with a speed of 5 move what is one meter above the origin of the
		   instance. It grows with the square of the height, so 0.01 is right for a tree of four meters and 0.5 for short grass.
		   The origin has to be at the foot, where nothing moves. Things that are made of several instances stay together if
		   these have the same sway and their origins are at the same height. */
		float sway{ 0.0f };
	};
}

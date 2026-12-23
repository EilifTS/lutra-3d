#pragma once

namespace l3d
{
	/* What the pixels of a texture are, which decides how they are read and filtered */
	enum class TextureContent
	{
		/* Colors to look at, which images store in sRGB. This is for base color and emissive textures. */
		Color,

		/* Numbers, such as those in normal, metallic-roughness and occlusion textures */
		Values,
	};

	/* What is outside of the texture coordinates from 0 to 1 */
	enum class TextureWrap
	{
		Repeat,

		/* The pixels at the edge */
		Clamp,
	};
}

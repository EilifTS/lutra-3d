#pragma once
#include <lutra-math/Types.h>

namespace l3d
{
	/* What decides how the instances with a material are drawn */
	struct SurfaceType
	{
		bool is_cutout{};
		bool is_double_sided{};

		/* Drawn after all the others, see TransparentDraws */
		bool is_transparent{};

		bool operator==(const SurfaceType&) const = default;

		/* Of those that are not transparent, which have a pipeline each */
		static constexpr u32 count = 4;
		u32 Index() const { return (is_cutout ? 1 : 0) + (is_double_sided ? 2 : 0); }
		static SurfaceType FromIndex(u32 index) { return { .is_cutout = index % 2 == 1, .is_double_sided = index / 2 == 1 }; }
	};
}

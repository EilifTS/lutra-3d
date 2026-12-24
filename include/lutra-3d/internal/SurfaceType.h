#pragma once
#include <lutra-math/Types.h>

namespace l3d
{
	/* What a material needs its own pipeline for */
	struct SurfaceType
	{
		bool is_cutout{};
		bool is_double_sided{};

		static constexpr u32 count = 4;
		u32 Index() const { return (is_cutout ? 1 : 0) + (is_double_sided ? 2 : 0); }
		static SurfaceType FromIndex(u32 index) { return { .is_cutout = index % 2 == 1, .is_double_sided = index / 2 == 1 }; }
	};
}

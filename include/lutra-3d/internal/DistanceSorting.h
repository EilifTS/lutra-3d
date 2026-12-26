#pragma once
#include <lutra-math/Types.h>
#include <vector>

namespace l3d
{
	struct Distance
	{
		/* Never negative */
		float squared{};

		/* Which thing is that far away */
		u32 position{};
	};

	/* Those that are equally far away keep their order. This is a radix sort, since comparing distances that are in no order
	   makes the processor guess wrong all the time. What is in the scratch vector does not matter, and it is kept to not
	   allocate memory each time. */
	void SortFarthestFirst(std::vector<Distance>& distances, std::vector<Distance>& scratch);
}

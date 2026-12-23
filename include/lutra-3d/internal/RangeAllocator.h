#pragma once
#include <lutra-math/Types.h>
#include <map>

namespace l3d
{
	/* Hands out ranges of a buffer that grows when there is no room */
	class RangeAllocator
	{
	public:
		/* Returns the offset of a range that nothing else has */
		u64 Allocate(u64 size);

		void Free(u64 offset, u64 size);

		/* The size that the buffer needs to have for every range so far */
		u64 Capacity() const { return capacity; }

	private:
		/* The sizes of the free ranges by their offset. Ranges that touch are always merged. */
		std::map<u64, u64> free_ranges{};
		u64 capacity{};
	};
}

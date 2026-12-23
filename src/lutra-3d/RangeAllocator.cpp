#include <lutra-3d/internal/RangeAllocator.h>
#include <algorithm>
#include <cassert>
#include <iterator>

namespace l3d
{
	u64 RangeAllocator::Allocate(u64 size)
	{
		const auto fitting_range = std::find_if(free_ranges.begin(), free_ranges.end(), [size](const auto& range) { return range.second >= size; });
		if (fitting_range == free_ranges.end())
		{
			const u64 offset = capacity;
			capacity += size;
			return offset;
		}

		const auto [offset, free_size] = *fitting_range;
		free_ranges.erase(fitting_range);
		if (free_size > size)
		{
			free_ranges.emplace(offset + size, free_size - size);
		}
		return offset;
	}

	void RangeAllocator::Free(u64 offset, u64 size)
	{
		assert(offset + size <= capacity);

		const auto next = free_ranges.upper_bound(offset);
		if (next != free_ranges.end() && next->first == offset + size)
		{
			size += next->second;
			free_ranges.erase(next);
		}

		const auto after = free_ranges.upper_bound(offset);
		if (after != free_ranges.begin())
		{
			const auto previous = std::prev(after);
			if (previous->first + previous->second == offset)
			{
				previous->second += size;
				return;
			}
		}
		free_ranges.emplace(offset, size);
	}
}

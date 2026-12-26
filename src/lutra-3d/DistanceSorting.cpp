#include <lutra-3d/internal/DistanceSorting.h>
#include <array>
#include <bit>
#include <utility>

namespace l3d
{
	/* Three digits make up the 32 bits of a distance */
	static constexpr u32 bits_per_digit = 11;
	static constexpr u32 digit_count = 3;
	static constexpr u32 values_per_digit = 1 << bits_per_digit;

	/* The bits of floats that are not negative are in the same order as the floats. Inverted, the farthest comes first. */
	static u32 get_digit(const Distance& distance, u32 digit)
	{
		const u32 farthest_first = ~std::bit_cast<u32>(distance.squared);
		return (farthest_first >> (digit * bits_per_digit)) % values_per_digit;
	}

	void SortFarthestFirst(std::vector<Distance>& distances, std::vector<Distance>& scratch)
	{
		std::array<std::array<u32, values_per_digit>, digit_count> counts{};
		for (const Distance& distance : distances)
		{
			for (u32 digit = 0; digit < digit_count; digit++)
			{
				counts[digit][get_digit(distance, digit)]++;
			}
		}

		/* From the least significant digit on, where each keeps the order of those before it */
		scratch.resize(distances.size());
		for (u32 digit = 0; digit < digit_count; digit++)
		{
			std::array<u32, values_per_digit> next_places{};
			u32 place = 0;
			for (u32 value = 0; value < values_per_digit; value++)
			{
				next_places[value] = place;
				place += counts[digit][value];
			}

			for (const Distance& distance : distances)
			{
				u32& next_place = next_places[get_digit(distance, digit)];
				scratch[next_place] = distance;
				next_place++;
			}
			std::swap(distances, scratch);
		}
	}
}

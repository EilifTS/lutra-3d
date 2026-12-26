#include <gtest/gtest.h>
#include <lutra-3d/internal/DistanceSorting.h>
#include <algorithm>
#include <functional>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

static std::vector<u32> get_sorted_positions(const std::vector<float>& squared_distances)
{
	std::vector<l3d::Distance> distances{};
	for (const float squared : squared_distances)
	{
		distances.push_back({ .squared = squared, .position = static_cast<u32>(distances.size()) });
	}

	std::vector<l3d::Distance> scratch{};
	l3d::SortFarthestFirst(distances, scratch);

	std::vector<u32> positions{};
	for (const l3d::Distance& distance : distances)
	{
		positions.push_back(distance.position);
	}
	return positions;
}

TEST(DistanceSorting, NoDistances_StaysEmpty)
{
	EXPECT_TRUE(get_sorted_positions({}).empty());
}

TEST(DistanceSorting, SmallAndLargeDistances_FarthestComesFirst)
{
	const std::vector<float> squared_distances = { 0.0f, 1e-30f, 3.0f, std::numeric_limits<float>::max(), 1e20f, 2.0f };

	EXPECT_EQ(get_sorted_positions(squared_distances), (std::vector<u32>{ 3, 4, 2, 5, 1, 0 }));
}

TEST(DistanceSorting, EqualDistances_KeepTheirOrder)
{
	EXPECT_EQ(get_sorted_positions({ 1.0f, 2.0f, 1.0f, 2.0f, 1.0f }), (std::vector<u32>{ 1, 3, 0, 2, 4 }));
}

TEST(DistanceSorting, ManyDistances_SameOrderAsAStableSort)
{
	std::mt19937 generator(1);
	std::uniform_int_distribution<int> get_random(0, 3000);
	std::vector<float> squared_distances(10000);
	std::ranges::generate(squared_distances, [&] { return 0.37f * static_cast<float>(get_random(generator)); });

	std::vector<u32> expected(squared_distances.size());
	std::iota(expected.begin(), expected.end(), 0);
	std::ranges::stable_sort(expected, std::ranges::greater{}, [&](u32 position) { return squared_distances[position]; });

	EXPECT_EQ(get_sorted_positions(squared_distances), expected);
}

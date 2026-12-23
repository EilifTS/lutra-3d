#include <gtest/gtest.h>
#include <lutra-3d/internal/RangeAllocator.h>

using l3d::RangeAllocator;

TEST(RangeAllocator, Allocate_WithoutFreeRanges_GrowsTheCapacity)
{
	RangeAllocator allocator{};

	EXPECT_EQ(allocator.Allocate(10), 0u);
	EXPECT_EQ(allocator.Allocate(5), 10u);
	EXPECT_EQ(allocator.Capacity(), 15u);
}

TEST(RangeAllocator, Allocate_AfterFree_ReusesTheRange)
{
	RangeAllocator allocator{};
	allocator.Allocate(10);
	allocator.Allocate(10);
	allocator.Free(0, 10);

	EXPECT_EQ(allocator.Allocate(4), 0u);
	EXPECT_EQ(allocator.Allocate(6), 4u);
	EXPECT_EQ(allocator.Allocate(1), 20u);
}

TEST(RangeAllocator, Allocate_LargerThanTheFreeRange_LeavesTheRange)
{
	RangeAllocator allocator{};
	allocator.Allocate(10);
	allocator.Allocate(10);
	allocator.Free(0, 10);

	EXPECT_EQ(allocator.Allocate(11), 20u);
	EXPECT_EQ(allocator.Allocate(10), 0u);
}

TEST(RangeAllocator, Free_BetweenFreeRanges_MergesAllThree)
{
	RangeAllocator allocator{};
	for (int i = 0; i < 4; i++)
	{
		allocator.Allocate(10);
	}

	allocator.Free(0, 10);
	allocator.Free(20, 10);
	allocator.Free(10, 10);

	EXPECT_EQ(allocator.Allocate(30), 0u);
	EXPECT_EQ(allocator.Capacity(), 40u);
}

TEST(RangeAllocator, Free_WithoutNeighbors_DoesNotMerge)
{
	RangeAllocator allocator{};
	for (int i = 0; i < 4; i++)
	{
		allocator.Allocate(10);
	}

	allocator.Free(0, 10);
	allocator.Free(20, 10);

	EXPECT_EQ(allocator.Allocate(20), 40u);
}

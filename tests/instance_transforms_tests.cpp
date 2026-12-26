#include <gtest/gtest.h>
#include <lutra-3d/internal/InstanceTransforms.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <vector>

namespace
{
	/* The transforms only have a position along x */
	l3d::gpu::Transform At(float x)
	{
		return { .rows = { { 1.0f, 0.0f, 0.0f, x }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } } };
	}

	struct InstanceTransformsTest
	{
		lgx::GraphicsContext ctx{ "Lutra3D tests" };
		l3d::InstanceTransforms transforms{ ctx, l3d::PipelineCreation::OnFirstUse };
		l3d::RetiredResources retired{};

		/* The instances from 0 on, each at its own index */
		void AddInstances(u32 count)
		{
			for (u32 i = 0; i < count; i++)
			{
				transforms.Add(i, At(static_cast<float>(i)), 0, 0);
			}
		}

		void Upload()
		{
			retired.DestroyAll(ctx);
			lgx::CommandBuffer cmd_buf(ctx);
			transforms.Upload(ctx, cmd_buf, retired);
			lgx::SubmitAndWait(ctx, cmd_buf);
		}

		std::vector<l3d::gpu::Instance> DownloadInstances(u32 count)
		{
			std::vector<l3d::gpu::Instance> instances(count);
			lgx::Download(ctx, transforms.Instances(), instances.data(), count * sizeof(l3d::gpu::Instance));
			return instances;
		}

		std::vector<float> GetPositions(u32 count)
		{
			std::vector<float> positions{};
			for (const l3d::gpu::Instance& instance : DownloadInstances(count))
			{
				positions.push_back(instance.transform.rows[0].w());
			}
			return positions;
		}

		std::vector<float> GetPreviousPositions(u32 count)
		{
			std::vector<l3d::gpu::Transform> transforms_of_last_image(count);
			lgx::Download(ctx, transforms.PreviousTransforms(), transforms_of_last_image.data(), count * sizeof(l3d::gpu::Transform));

			std::vector<float> positions{};
			for (const l3d::gpu::Transform& transform : transforms_of_last_image)
			{
				positions.push_back(transform.rows[0].w());
			}
			return positions;
		}
	};
}

TEST(InstanceTransforms, Add_HasEverythingAndNoMotion)
{
	InstanceTransformsTest test{};
	const l3d::gpu::Transform transform{ .rows = { { 1.0f, 2.0f, 3.0f, 4.0f }, { 5.0f, 6.0f, 7.0f, 8.0f }, { 9.0f, 10.0f, 11.0f, 12.0f } } };
	test.transforms.Add(0, At(0.0f), 0, 0);
	test.transforms.Add(1, transform, 13, 14);

	test.Upload();

	const l3d::gpu::Instance instance = test.DownloadInstances(2)[1];
	for (int row = 0; row < 3; row++)
	{
		EXPECT_EQ(instance.transform.rows[row], transform.rows[row]);
	}
	EXPECT_EQ(instance.material_index, 13u);
	EXPECT_EQ(instance.previous_vertex_offset, 14u);
	EXPECT_EQ(test.GetPreviousPositions(2), (std::vector<float>{ 0.0f, 4.0f }));
}

TEST(InstanceTransforms, Set_KeepsTheRestOfTheInstance)
{
	InstanceTransformsTest test{};
	test.transforms.Add(0, At(1.0f), 13, 14);
	test.Upload();

	test.transforms.Set(0, At(2.0f));
	test.Upload();

	const l3d::gpu::Instance instance = test.DownloadInstances(1)[0];
	EXPECT_EQ(instance.transform.rows[0].w(), 2.0f);
	EXPECT_EQ(instance.material_index, 13u);
	EXPECT_EQ(instance.previous_vertex_offset, 14u);
}

TEST(InstanceTransforms, Set_KeepsWhereItWasInTheLastImage)
{
	InstanceTransformsTest test{};
	test.AddInstances(1);
	test.Upload();

	test.transforms.Set(0, At(10.0f));
	test.Upload();
	test.transforms.Set(0, At(20.0f));
	test.Upload();

	EXPECT_EQ(test.GetPositions(1), (std::vector<float>{ 20.0f }));
	EXPECT_EQ(test.GetPreviousPositions(1), (std::vector<float>{ 10.0f }));
}

TEST(InstanceTransforms, UploadWithoutChanges_StopsTheMotion)
{
	InstanceTransformsTest test{};
	test.AddInstances(1);
	test.Upload();
	test.transforms.Set(0, At(10.0f));
	test.Upload();

	test.Upload();

	EXPECT_EQ(test.GetPositions(1), (std::vector<float>{ 10.0f }));
	EXPECT_EQ(test.GetPreviousPositions(1), (std::vector<float>{ 10.0f }));
}

TEST(InstanceTransforms, SetTwice_OnlyCountsTheLastOne)
{
	InstanceTransformsTest test{};
	test.AddInstances(1);
	test.Upload();

	test.transforms.Set(0, At(10.0f));
	test.transforms.Set(0, At(20.0f));
	test.Upload();

	EXPECT_EQ(test.GetPositions(1), (std::vector<float>{ 20.0f }));
	EXPECT_EQ(test.GetPreviousPositions(1), (std::vector<float>{ 0.0f }));
}

TEST(InstanceTransforms, SetBeforeTheFirstUpload_GivesNoMotion)
{
	InstanceTransformsTest test{};
	test.AddInstances(1);

	test.transforms.Set(0, At(10.0f));
	test.Upload();

	EXPECT_EQ(test.GetPositions(1), (std::vector<float>{ 10.0f }));
	EXPECT_EQ(test.GetPreviousPositions(1), (std::vector<float>{ 10.0f }));
}

TEST(InstanceTransforms, AddInThePlaceOfAnotherThatMoved_GivesNoMotion)
{
	InstanceTransformsTest test{};
	test.AddInstances(1);
	test.Upload();
	test.transforms.Set(0, At(10.0f));
	test.Upload();

	test.transforms.Add(0, At(20.0f), 0, 0);
	test.Upload();

	EXPECT_EQ(test.GetPositions(1), (std::vector<float>{ 20.0f }));
	EXPECT_EQ(test.GetPreviousPositions(1), (std::vector<float>{ 20.0f }));
}

/* Enough instances for several words of bits and groups of the shader */
TEST(InstanceTransforms, SetOfSpreadOutInstances_OnlyMovesThose)
{
	constexpr u32 count = 1000;
	constexpr u32 distance_between_moved = 7;
	InstanceTransformsTest test{};
	test.AddInstances(count);
	test.Upload();

	std::vector<float> expected{};
	std::vector<float> expected_previous{};
	for (u32 i = 0; i < count; i++)
	{
		const bool is_moved = i % distance_between_moved == 0;
		if (is_moved)
		{
			test.transforms.Set(i, At(-static_cast<float>(i)));
		}
		expected.push_back(is_moved ? -static_cast<float>(i) : static_cast<float>(i));
		expected_previous.push_back(static_cast<float>(i));
	}
	test.Upload();

	EXPECT_EQ(test.GetPositions(count), expected);
	EXPECT_EQ(test.GetPreviousPositions(count), expected_previous);
}

TEST(InstanceTransforms, GrowingBeyondTheInitialBuffers_KeepsWhatWasThere)
{
	constexpr u32 count = 3000;
	InstanceTransformsTest test{};
	test.AddInstances(1);
	test.Upload();
	test.transforms.Set(0, At(10.0f));
	test.Upload();

	std::vector<float> expected{ 10.0f };
	for (u32 i = 1; i < count; i++)
	{
		test.transforms.Add(i, At(static_cast<float>(i)), 0, 0);
		expected.push_back(static_cast<float>(i));
	}
	test.Upload();

	EXPECT_EQ(test.GetPositions(count), expected);
	EXPECT_EQ(test.GetPreviousPositions(count), expected);
}

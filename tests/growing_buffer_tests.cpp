#include <gtest/gtest.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <vector>

TEST(GrowingBuffer, GrowingTwiceInOneCommandBuffer_KeepsWhatWasThere)
{
	lgx::GraphicsContext ctx("Lutra3D tests");
	l3d::RetiredResources retired{};
	l3d::GrowingBuffer buffer(ctx, sizeof(u32), lgx::ResourceUsage::ShaderRead);
	const std::vector<u32> expected = { 10, 11, 12 };

	lgx::CommandBuffer cmd_buf(ctx);
	for (u64 i = 0; i < expected.size(); i++)
	{
		buffer.BeginWrites(ctx, cmd_buf, retired, (i + 1) * sizeof(u32));
		buffer.Write(cmd_buf, &expected[i], sizeof(u32), i * sizeof(u32));
		buffer.EndWrites(cmd_buf);
	}
	lgx::SubmitAndWait(ctx, cmd_buf);
	retired.DestroyAll(ctx);

	std::vector<u32> content(expected.size());
	lgx::Download(ctx, buffer.Current(), content.data(), content.size() * sizeof(u32));
	EXPECT_EQ(content, expected);
}

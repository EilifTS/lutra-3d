#include <gtest/gtest.h>
#include <lutra-3d/Renderer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <array>
#include <cstdint>
#include <vector>

TEST(Renderer, Render_FillsTheTargetWithTheBackgroundColor)
{
	constexpr u32 width = 4;
	constexpr u32 height = 3;
	lgx::GraphicsContext ctx("Test context");
	lgx::RenderTarget render_target(ctx, width, height);
	const l3d::Renderer renderer({ 1.0f, 0.0f, 0.2f, 1.0f });

	lgx::CommandBuffer cmd_buf(ctx);
	renderer.Render(cmd_buf, render_target.DefaultView(), width, height);
	cmd_buf.Barrier(render_target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(ctx, cmd_buf);

	using Pixel = std::array<uint8_t, 4>;
	std::vector<Pixel> pixels(width * height);
	lgx::Download(ctx, render_target, pixels.data());
	EXPECT_EQ(pixels, std::vector<Pixel>(width * height, Pixel{ 255, 0, 51, 255 }));
}

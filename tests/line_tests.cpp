#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <array>
#include <vector>

namespace
{
	const Pixel black{ 0, 0, 0, 255 };

	/* Linear, and as it is on the screen */
	const lma::vec3 color{ 1.0f, 0.5f, 0.0f };
	const Pixel color_on_screen{ 255, 188, 0, 255 };

	/* In the dark, where only the lines are seen */
	struct LineTest : SceneTest
	{
		LineTest() { scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) }; }

		void AddDarkSquare(const l3d::Transform& transform)
		{
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .double_sided = true });
			scene.AddInstance({ .mesh = AddSquare(scene), .material = material, .transform = transform.ToMatrix() });
		}
	};

	/* From the left to the right of the image */
	l3d::Line create_wide_line(float height, float z)
	{
		return { .start = { -20.0f, height, z }, .end = { 20.0f, height, z }, .color = color };
	}
}

TEST(Line, InFrontOfSomething_HasItsOwnColor_WhateverTheCameraDoesToOthers)
{
	LineTest test{};
	test.AddDarkSquare({ .position = { 0.0f, 0.0f, -3.0f } });
	test.camera.exposure = 4.0f;
	test.camera.color_grading.tint = { 0.0f, 0.5f, 1.0f };
	test.scene.SetLines(std::array{ create_wide_line(0.0f, -2.0f) });

	const RenderedImage image = test.Render();

	ExpectNear(image.Middle(), color_on_screen, 1);
	ExpectNear(image.At(0.0f, 0.1f), black, 0);
	ExpectNear(image.At(0.0f, -0.1f), black, 0);
}

TEST(Line, BehindSomething_IsOnlySeenNextToIt)
{
	LineTest test{};
	test.AddDarkSquare({ .position = { 0.0f, 0.0f, -2.0f } });
	test.scene.SetLines(std::array{ create_wide_line(0.0f, -3.0f) });

	const RenderedImage image = test.Render();

	ExpectNear(image.Middle(), black, 0);
	ExpectNear(image.At(-0.49f, 0.0f), black, 0);
	ExpectNear(image.At(0.49f, 0.0f), black, 0);
	ExpectNear(image.At(-0.51f, 0.0f), color_on_screen, 1);
	ExpectNear(image.At(0.51f, 0.0f), color_on_screen, 1);
}

TEST(Line, OnAFloorSeenFromLowDown_HasNoGaps)
{
	LineTest test{};
	const float quarter_turn = 0.5f * static_cast<float>(lma::pi);
	test.AddDarkSquare({ .position = { 0.0f, -1.0f, -10.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = { 20.0f, 20.0f, 20.0f } });
	std::vector<l3d::Line> lines{};
	for (float z = -1.5f; z > -9.0f; z -= 0.37f)
	{
		lines.push_back(create_wide_line(-1.0f, z));
	}
	lines.push_back({ .start = { 0.1f, -1.0f, -1.5f }, .end = { 1.5f, -1.0f, -9.0f }, .color = color });

	for (const l3d::Line& line : lines)
	{
		test.scene.SetLines(std::array{ line });
		const RenderedImage on_the_floor = test.Render();
		test.scene.SetLines(std::array{ l3d::Line{ .start = line.start * 0.5f, .end = line.end * 0.5f, .color = line.color } });
		const RenderedImage above_the_floor = test.Render();

		SCOPED_TRACE(testing::Message() << "from " << line.start.z() << " to " << line.end.z());
		EXPECT_EQ(on_the_floor.pixels, above_the_floor.pixels);
	}
}

TEST(Line, AfterSetLines_IsReplaced)
{
	LineTest test{};
	test.scene.SetLines(std::array{ create_wide_line(1.0f, -2.0f) });

	const RenderedImage first = test.Render();
	test.scene.SetLines(std::array{ create_wide_line(-1.0f, -2.0f) });
	const RenderedImage second = test.Render();
	test.scene.SetLines({});
	const RenderedImage without = test.Render();

	const auto count_colored = [](const RenderedImage& image) { return std::ranges::count_if(image.pixels, [](const Pixel& pixel) { return pixel != black; }); };
	EXPECT_NE(first.pixels, second.pixels);
	EXPECT_EQ(count_colored(first), RenderedImage::size);
	EXPECT_EQ(count_colored(second), RenderedImage::size);
	EXPECT_EQ(count_colored(without), 0);
}

TEST(Line, OnAnSrgbTarget_HasTheSameColor)
{
	LineTest test{};
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8Srgb);
	l3d::Renderer renderer(test.ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8Srgb, l3d::PipelineCreation::OnFirstUse);
	test.scene.SetLines(std::array{ create_wide_line(0.0f, -2.0f) });

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	ExpectNear(DownloadImage(test.ctx, target).Middle(), color_on_screen, 1);
}

TEST(Line, WithTemporalAntialiasing_StaysInItsPlace)
{
	LineTest test{};
	test.AddDarkSquare({ .position = { 0.0f, 0.0f, -5.0f }, .scale = { 3.0f, 3.0f, 3.0f } });
	test.scene.SetLines(std::array{
		l3d::Line{ .start = { -2.0f, -1.0f, -5.0f }, .end = { 2.0f, 1.5f, -5.0f }, .color = color },
		create_wide_line(1.0f, -2.0f),
	});
	const RenderedImage without_antialiasing = test.Render();
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	for (int i = 0; i < 8; i++)
	{
		const RenderedImage image = test.Render();

		EXPECT_EQ(image.pixels, without_antialiasing.pixels) << "in image " << i;
	}
}

TEST(Line, OfMoreThanFitInTheFirstBuffer_IsDrawn)
{
	LineTest test{};
	std::vector<l3d::Line> lines(1000, create_wide_line(1.0f, -2.0f));
	lines.push_back(create_wide_line(0.0f, -2.0f));
	test.scene.SetLines(lines);

	const RenderedImage image = test.Render();

	ExpectNear(image.Middle(), color_on_screen, 1);
}

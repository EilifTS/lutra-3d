#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };

	/* Enough images for the history to have every offset several times */
	constexpr int settling_image_count = 40;

	/* The size of a pixel at a distance of 4 from the camera */
	constexpr float wall_distance = 4.0f;
	constexpr float pixel_size = 2.0f * wall_distance / RenderedImage::size;

	/* Things that give off light by themselves, in front of a black sky */
	struct AntialiasingTest : SceneTest
	{
		AntialiasingTest()
		{
			scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };
			renderer.SetAntialiasing(ctx, l3d::Antialiasing::Temporal);
		}

		l3d::InstanceHandle AddGlowingSquare(const l3d::Transform& transform, float brightness = 0.5f)
		{
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .roughness = 1.0f, .emissive = white * brightness });
			return scene.AddInstance({ .mesh = AddSquare(scene), .material = material, .transform = transform.ToMatrix() });
		}

		/* A wall with stripes that are each four pixels wide */
		l3d::InstanceHandle AddStripes(const l3d::Transform& transform, bool has_joint = false, float sway = 0.0f)
		{
			const Pixel bright{ 200, 200, 200, 255 };
			const Pixel dark{ 20, 20, 20, 255 };
			const l3d::TextureHandle texture = scene.AddTexture(CreateImage(8, 1, { bright, bright, bright, bright, dark, dark, dark, dark }), l3d::TextureContent::Color);
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .roughness = 1.0f, .emissive = white, .emissive_texture = texture, .sway = sway });
			const float stripe_pair_count = 2.0f * transform.scale.x() / (8.0f * pixel_size);
			return scene.AddInstance({ .mesh = AddSquare(scene, { .texture_repeats = stripe_pair_count, .has_joint = has_joint }), .material = material, .transform = transform.ToMatrix() });
		}

		/* Moves the only joint of the instance to the side */
		void MoveJoint(l3d::InstanceHandle instance, const l3d::Transform& transform, float pixels)
		{
			const l3d::Transform joint{ .position = { pixels * pixel_size / transform.scale.x(), 0.0f, 0.0f } };
			scene.SetPose(instance, std::array{ joint.ToMatrix() });
		}

		RenderedImage RenderSettled()
		{
			for (int i = 1; i < settling_image_count; i++)
			{
				Render();
			}
			return Render();
		}
	};

	/* Enough for what is wrong with the motion to add up */
	constexpr int moving_image_count = 20;

	const l3d::Transform tilted_square{ .position = { 0.0f, 0.0f, -wall_distance }, .rotation = lma::quat::RotationZ(0.3f) };
	const l3d::Transform wall_transform{ .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * (2.0f * wall_distance) };

	/* Counted in pixels from the middle of the image, to the right and up */
	int GetBrightness(const RenderedImage& image, int column, int row)
	{
		constexpr int middle = RenderedImage::size / 2;
		return image.pixels[(middle - row) * RenderedImage::size + middle + column].r;
	}

	int GetLargestDifference(const RenderedImage& a, const RenderedImage& b)
	{
		int largest_difference = 0;
		for (size_t i = 0; i < a.pixels.size(); i++)
		{
			largest_difference = std::max(largest_difference, std::abs(a.pixels[i].r - b.pixels[i].r));
		}
		return largest_difference;
	}

	/* The root of the average squared difference, in the middle of the images. At the sides, something that moved into the
	   image has not been there for long enough to be smooth. */
	float GetAverageDifference(const RenderedImage& a, const RenderedImage& b)
	{
		constexpr u32 size = RenderedImage::size;
		constexpr u32 border = size / 4;
		float sum = 0.0f;
		for (u32 row = border; row < size - border; row++)
		{
			for (u32 column = border; column < size - border; column++)
			{
				const u32 pixel = row * size + column;
				const float difference = static_cast<float>(a.pixels[pixel].r) - static_cast<float>(b.pixels[pixel].r);
				sum += difference * difference;
			}
		}
		constexpr float pixel_count = (size - 2 * border) * (size - 2 * border);
		return std::sqrt(sum / pixel_count);
	}

	/* What the texture may lose while it moves, since the history is read between its pixels each time. Without motion in
	   the shader it is more than twice as much. */
	constexpr float largest_blur = 28.0f;
}

TEST(Antialiasing, FirstImage_IsTheSameAsWithout)
{
	AntialiasingTest test{};
	test.AddGlowingSquare(tilted_square);

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::None);
	const RenderedImage image_without = test.Render();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	EXPECT_LE(GetLargestDifference(test.Render(), image_without), 1);
}

TEST(Antialiasing, Edges_ShowHowMuchOfEachPixelIsCovered)
{
	/* The middle of the image is the middle of a pixel, so this covers three quarters of the pixels at the left edge and a
	   quarter of those at the top edge */
	AntialiasingTest test{};
	const float left = 3.75f * pixel_size;
	const float top = 5.75f * pixel_size;
	test.AddGlowingSquare({ .position = { left + 1.0f, top - 1.0f, -wall_distance } });

	const RenderedImage image = test.RenderSettled();

	const int inside = GetBrightness(image, 8, 0);
	const int mostly_covered = GetBrightness(image, 4, 0);
	const int barely_covered = GetBrightness(image, 8, 6);
	EXPECT_EQ(GetBrightness(image, 3, 0), black.r);
	EXPECT_EQ(GetBrightness(image, 8, 7), black.r);
	EXPECT_EQ(GetBrightness(image, 5, 0), inside);
	EXPECT_EQ(GetBrightness(image, 8, 5), inside);

	/* Wide ranges around a quarter and three quarters of the light, since the screen does not show it linearly */
	EXPECT_GT(barely_covered, 50);
	EXPECT_LT(barely_covered, 115);
	EXPECT_GT(mostly_covered, 140);
	EXPECT_LT(mostly_covered, inside - 10);
}

TEST(Antialiasing, SixteenImages_AreEnough)
{
	AntialiasingTest test{};
	test.AddGlowingSquare(tilted_square);
	RenderedImage image{};
	for (int i = 0; i < 16; i++)
	{
		image = test.Render();
	}

	EXPECT_LE(GetLargestDifference(image, test.RenderSettled()), 16);
}

TEST(Antialiasing, StillImage_DoesNotFlicker)
{
	AntialiasingTest test{};
	test.AddGlowingSquare(tilted_square);
	RenderedImage last_image = test.RenderSettled();

	/* A new image counts for a twentieth, which can change what is nearly black by this much on the screen */
	constexpr int largest_change = 16;
	for (int i = 0; i < 16; i++)
	{
		const RenderedImage image = test.Render();
		EXPECT_LE(GetLargestDifference(image, last_image), largest_change);
		last_image = image;
	}
}

TEST(Antialiasing, StillTexture_StaysAsSharpAsWithout)
{
	AntialiasingTest test{};
	test.AddStripes(wall_transform);
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::None);
	const RenderedImage image_without = test.Render();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	EXPECT_LT(GetAverageDifference(test.RenderSettled(), image_without), 8.0f);
}

/* In pixels per image */
class AntialiasingInMotion : public testing::TestWithParam<float>
{
};

INSTANTIATE_TEST_SUITE_P(, AntialiasingInMotion, testing::Values(0.3f, 1.0f, 2.3f),
	[](const testing::TestParamInfo<float>& test) { return std::to_string(std::lround(10.0f * test.param)) + "TenthsOfAPixel"; });

TEST_P(AntialiasingInMotion, Texture_StaysSharpOnAMovingInstance)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle stripes = test.AddStripes(wall_transform);

	l3d::Transform transform = wall_transform;
	RenderedImage image{};
	for (int i = 0; i < moving_image_count; i++)
	{
		transform.position += lma::vec3(GetParam() * pixel_size, 0.0f, 0.0f);
		test.scene.SetTransform(stripes, transform.ToMatrix());
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, test.RenderSettled()), largest_blur);
}

TEST_P(AntialiasingInMotion, Texture_StaysSharpOnMovingJoints)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle stripes = test.AddStripes(wall_transform, true);

	RenderedImage image{};
	for (int i = 1; i <= moving_image_count; i++)
	{
		test.MoveJoint(stripes, wall_transform, i * GetParam());
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, test.RenderSettled()), largest_blur);
}

TEST_P(AntialiasingInMotion, JointsThatMoveAgainstTheirInstance_LookLikeTheyAreStill)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle stripes = test.AddStripes(wall_transform, true);
	const RenderedImage still_image = test.RenderSettled();

	l3d::Transform transform = wall_transform;
	RenderedImage image{};
	for (int i = 1; i <= moving_image_count; i++)
	{
		transform.position += lma::vec3(GetParam() * pixel_size, 0.0f, 0.0f);
		test.scene.SetTransform(stripes, transform.ToMatrix());
		test.MoveJoint(stripes, wall_transform, -i * GetParam());
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, still_image), 4.0f);
}

TEST_P(AntialiasingInMotion, Texture_StaysSharpWithAMovingCamera)
{
	AntialiasingTest test{};
	test.AddStripes(wall_transform);

	RenderedImage image{};
	for (int i = 0; i < moving_image_count; i++)
	{
		test.camera.position += lma::vec3(GetParam() * pixel_size, 0.0f, 0.0f);
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, test.RenderSettled()), largest_blur);
}

TEST(Antialiasing, Texture_StaysSharpInTheWind)
{
	AntialiasingTest test{};
	const bool has_joint = false;
	const float about_a_pixel_per_image = 0.06f;
	test.AddStripes(wall_transform, has_joint, about_a_pixel_per_image);
	const double start_that_ends_within_a_gust = 2.4;
	test.scene.wind = { .direction = { 1.0f, 0.0f }, .time = start_that_ends_within_a_gust };

	RenderedImage image{};
	for (int i = 0; i < moving_image_count; i++)
	{
		test.scene.wind.time += 0.05;
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, test.RenderSettled()), largest_blur);
}

TEST(Antialiasing, InstanceThatStops_IsSharpAgain)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle stripes = test.AddStripes(wall_transform);
	const RenderedImage image_before = test.RenderSettled();

	/* By two pairs of stripes, which look the same as before */
	l3d::Transform transform = wall_transform;
	for (int i = 0; i < 8; i++)
	{
		transform.position += lma::vec3(2.0f * pixel_size, 0.0f, 0.0f);
		test.scene.SetTransform(stripes, transform.ToMatrix());
		test.Render();
	}

	EXPECT_LE(GetLargestDifference(test.RenderSettled(), image_before), 8);
}

TEST(Antialiasing, JointsThatStop_AreSharpAgain)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle stripes = test.AddStripes(wall_transform, true);
	const RenderedImage image_before = test.RenderSettled();

	/* By two pairs of stripes, which look the same as before */
	for (int i = 1; i <= 8; i++)
	{
		test.MoveJoint(stripes, wall_transform, 2.0f * i);
		test.Render();
	}

	EXPECT_LE(GetLargestDifference(test.RenderSettled(), image_before), 8);
}

TEST(Antialiasing, FirstPose_HasNoMotion)
{
	AntialiasingTest test{};
	test.AddStripes(wall_transform);
	const RenderedImage image_without_joints = test.Render();
	AntialiasingTest skinned_test{};
	const l3d::InstanceHandle stripes = skinned_test.AddStripes({ .position = wall_transform.position + lma::vec3(3.0f, 0.0f, 0.0f), .scale = wall_transform.scale }, true);

	skinned_test.MoveJoint(stripes, wall_transform, -3.0f / pixel_size);
	RenderedImage image = skinned_test.Render();
	EXPECT_LE(GetLargestDifference(image, image_without_joints), 1);

	image = skinned_test.Render();
	EXPECT_LE(GetLargestDifference(image, test.Render()), 1);
}

TEST(Antialiasing, MovingInstance_LeavesNoTrail)
{
	AntialiasingTest test{};
	l3d::Transform transform{ .position = { -2.0f, 0.0f, -wall_distance } };
	const l3d::InstanceHandle square = test.AddGlowingSquare(transform);
	test.RenderSettled();

	RenderedImage image{};
	for (int i = 0; i < 8; i++)
	{
		transform.position += lma::vec3(4.0f * pixel_size, 0.0f, 0.0f);
		test.scene.SetTransform(square, transform.ToMatrix());
		image = test.Render();
	}

	/* It is 32 pixels further to the right now, and is 16 pixels wide */
	const int left_edge = static_cast<int>(std::lround((transform.position.x() - 1.0f) / pixel_size));
	EXPECT_GT(GetBrightness(image, left_edge + 3, 0), 150);
	constexpr int first_column = -static_cast<int>(RenderedImage::size / 2);
	for (int column = first_column; column < left_edge - 1; column++)
	{
		SCOPED_TRACE(column);
		EXPECT_EQ(GetBrightness(image, column, 0), black.r);
	}
}

/* The background has no motion, but the part of an edge that is in its pixels does */
TEST(Antialiasing, EdgesOfAMovingInstance_StaySmooth)
{
	AntialiasingTest test{};
	l3d::Transform transform = tilted_square;
	transform.position += lma::vec3(-moving_image_count * pixel_size, 0.0f, 0.0f);
	const l3d::InstanceHandle square = test.AddGlowingSquare(transform);

	RenderedImage image{};
	for (int i = 0; i < moving_image_count; i++)
	{
		transform.position += lma::vec3(pixel_size, 0.0f, 0.0f);
		test.scene.SetTransform(square, transform.ToMatrix());
		image = test.Render();
	}

	EXPECT_LT(GetAverageDifference(image, test.RenderSettled()), 5.0f);
}

TEST(Antialiasing, TurningCamera_KeepsTheSkyWhereItIs)
{
	AntialiasingTest test{};
	test.scene.lighting.sky = { .zenith = {}, .horizon = white * 0.5f, .ground = {} };
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::None);
	const float angle = 0.4f;
	test.camera.rotation = lma::quat::RotationX(angle);
	const RenderedImage expected_image = test.Render();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	RenderedImage image{};
	for (int i = 1; i <= moving_image_count; i++)
	{
		test.camera.rotation = lma::quat::RotationX(angle * static_cast<float>(i) / moving_image_count);
		image = test.Render();
	}

	/* Above the horizon, the sky gets darker by eight for each pixel */
	for (int row = -10; row < 5; row++)
	{
		SCOPED_TRACE(row);
		EXPECT_NEAR(GetBrightness(image, 0, row), GetBrightness(expected_image, 0, row), 2);
	}
}

TEST(Antialiasing, Resize_StartsAgain)
{
	AntialiasingTest test{};
	test.AddGlowingSquare(tilted_square);
	const RenderedImage first_image = test.Render();
	test.RenderSettled();

	test.renderer.Resize(test.ctx, RenderedImage::size, RenderedImage::size);

	EXPECT_EQ(test.Render().pixels, first_image.pixels);
}

TEST(Antialiasing, TurnedOffAgain_LeavesNoHistory)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle square = test.AddGlowingSquare(tilted_square);
	test.RenderSettled();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::None);
	test.scene.RemoveInstance(square);

	EXPECT_EQ(test.Render().Middle(), black);
}

/* The new instance gets the place of the one that was removed, which was somewhere else */
TEST(Antialiasing, InstanceAddedAfterAnotherMoved_HasNoMotionOfItsOwn)
{
	AntialiasingTest test{};
	const l3d::InstanceHandle removed_instance = test.AddGlowingSquare({ .position = { 0.0f, 0.0f, 10.0f } });
	test.Render();
	test.scene.SetTransform(removed_instance, l3d::Transform{ .position = { 0.0f, 0.0f, 20.0f } }.ToMatrix());
	test.scene.RemoveInstance(removed_instance);
	test.AddStripes(wall_transform);
	const RenderedImage image = test.RenderSettled();

	AntialiasingTest expected_test{};
	expected_test.AddStripes(wall_transform);

	EXPECT_LE(GetLargestDifference(image, expected_test.RenderSettled()), 3);
}

/* Lights and sums of them can be brighter than everything else by any factor */
TEST(Antialiasing, VeryBrightEdge_IsSmoothToo)
{
	AntialiasingTest test{};
	const float left = 4.0f * pixel_size;
	test.AddGlowingSquare({ .position = { left + 1.0f, 0.0f, -wall_distance } }, 1000.0f);

	const RenderedImage image = test.RenderSettled();

	const int half_covered = GetBrightness(image, 4, 0);
	EXPECT_EQ(GetBrightness(image, 3, 0), black.r);
	EXPECT_GT(half_covered, 100);
	EXPECT_LT(half_covered, GetBrightness(image, 5, 0) - 5);
}

/* The limits for the history come from several pixels, so together they allow colors that none of them has. With these
   colors, some of them have more red than any light can have. */
TEST(Antialiasing, VeryBrightColorsNextToEachOther_GetNoBrighter)
{
	AntialiasingTest test{};
	const float brightness = 20.0f;
	const auto add_wall = [&](const l3d::Material& material, float texture_repeats)
		{
			/* Half a pixel to the side, so that every pixel is in the middle of a texel */
			l3d::Transform transform = wall_transform;
			transform.position += lma::vec3(0.5f * pixel_size, 0.0f, 0.0f);
			return test.scene.AddInstance({ .mesh = AddSquare(test.scene, { .texture_repeats = texture_repeats }), .material = test.scene.AddMaterial(material), .transform = transform.ToMatrix() });
		};
	const l3d::InstanceHandle average_wall = add_wall({ .base_color = {}, .emissive = lma::vec3(1.0f, 2.0f / 3.0f, 2.0f / 3.0f) * brightness }, 1.0f);
	const RenderedImage average_image = test.RenderSettled();
	test.scene.RemoveInstance(average_wall);
	const l3d::InstanceHandle red_wall = add_wall({ .base_color = {}, .emissive = lma::vec3(brightness, 0.0f, 0.0f) }, 1.0f);
	test.RenderSettled();

	test.scene.RemoveInstance(red_wall);
	const Pixel magenta{ 255, 0, 255, 255 };
	const Pixel yellow{ 255, 255, 0, 255 };
	const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(3, 1, { magenta, { 255, 255, 255, 255 }, yellow }), l3d::TextureContent::Color);
	const float repeats = 2.0f * wall_transform.scale.x() / (3.0f * pixel_size);
	add_wall({ .base_color = {}, .emissive = white * brightness, .emissive_texture = texture }, repeats);
	const RenderedImage image = test.Render();

	/* It is between red and the average. The brighter a color is, the closer to white it is on the screen. */
	EXPECT_LT(image.Middle().g, average_image.Middle().g);
}

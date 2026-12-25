#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <limits>

namespace
{
	const Pixel black{ 0, 0, 0, 255 };
	const Pixel white{ 255, 255, 255, 255 };

	/* A square that shines in front of a camera, with nothing else to see. The half size is relative to that of the image. */
	struct ShiningSquareTest : SceneTest
	{
		ShiningSquareTest(float half_size, const lma::vec3& light)
		{
			constexpr float distance = 2.0f;
			const float half_width = half_size * distance;
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .emissive = light });
			const l3d::Transform transform{ .position = { 0.0f, 0.0f, -distance }, .scale = { half_width, half_width, 1.0f } };
			scene.AddInstance({ .mesh = AddSquare(scene), .material = material, .transform = transform.ToMatrix() });
			scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };
			camera.bloom = 0.1f;
		}
	};

	/* The red of a pixel at a distance to the right of the middle, relative to the size of the image */
	int GetRedNextToTheMiddle(ShiningSquareTest& test, u32 size, float distance)
	{
		test.renderer.Resize(test.ctx, size, size);
		lgx::RenderTarget target(test.ctx, size, size);
		lgx::CommandBuffer cmd_buf(test.ctx);
		test.scene.UploadChanges(test.ctx, cmd_buf);
		test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
		cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
		lgx::SubmitAndWait(test.ctx, cmd_buf);

		std::vector<Pixel> pixels(size * size);
		lgx::Download(test.ctx, target, pixels.data());
		const u32 column = static_cast<u32>((0.5f + distance) * static_cast<float>(size));
		return pixels[size / 2 * size + column].r;
	}
}

TEST(Bloom, ByDefault_IsNotThere)
{
	ShiningSquareTest test(0.2f, { 20.0f, 20.0f, 20.0f });
	test.camera.bloom = l3d::Camera{}.bloom;

	const RenderedImage image = test.Render();

	EXPECT_EQ(image.Middle(), white);
	EXPECT_EQ(image.At(0.25f, 0.0f), black);
}

TEST(Bloom, AroundALight_IsWeakerFurtherAway)
{
	ShiningSquareTest test(0.2f, { 20.0f, 20.0f, 20.0f });

	const RenderedImage image = test.Render();

	EXPECT_EQ(image.Middle(), white);
	EXPECT_GT(image.At(0.3f, 0.0f).r, 80);
	EXPECT_LT(image.At(0.5f, 0.0f).r, image.At(0.3f, 0.0f).r - 30);
	EXPECT_LT(image.At(0.9f, 0.0f).r, image.At(0.5f, 0.0f).r);
}

TEST(Bloom, AroundALight_IsTheSameOnEverySide)
{
	ShiningSquareTest test(0.2f, { 20.0f, 20.0f, 20.0f });

	const RenderedImage image = test.Render();

	for (const float distance : { 0.3f, 0.5f, 0.7f })
	{
		SCOPED_TRACE(testing::Message() << "distance " << distance);
		const Pixel right = image.At(distance, 0.0f);
		ExpectNear(image.At(-distance, 0.0f), right, 6);
		ExpectNear(image.At(0.0f, distance), right, 6);
		ExpectNear(image.At(0.0f, -distance), right, 6);
	}
}

TEST(Bloom, AroundAColoredLight_HasItsColor)
{
	ShiningSquareTest test(0.2f, { 0.0f, 10.0f, 0.0f });

	const Pixel glow = test.Render().At(0.3f, 0.0f);

	EXPECT_GT(glow.g, 50);
	EXPECT_LT(glow.r, 5);
	EXPECT_LT(glow.b, 5);
}

/* The light is only moved, so there is as much of it as before */
TEST(Bloom, WithTheSameLightEverywhere_ChangesNothing)
{
	SceneTest test{};
	test.scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({ 0.5f, 0.3f, 0.1f }) };
	const Pixel color_without_bloom = test.Render().Middle();
	test.camera.bloom = 1.0f;

	const RenderedImage image = test.Render();

	ExpectNear(image.Middle(), color_without_bloom, 1);
	ExpectNear(image.At(-0.99f, 0.99f), color_without_bloom, 1);
	ExpectNear(image.At(0.99f, -0.99f), color_without_bloom, 1);
}

TEST(Bloom, InALargerImage_GoesEquallyFar)
{
	ShiningSquareTest test(0.2f, { 20.0f, 20.0f, 20.0f });
	for (const float distance : { 0.14f, 0.18f })
	{
		SCOPED_TRACE(testing::Message() << "distance " << distance);
		const int red = GetRedNextToTheMiddle(test, 129, distance);
		EXPECT_GT(red, 30);
		EXPECT_NEAR(GetRedNextToTheMiddle(test, 255, distance), red, 12);
		EXPECT_NEAR(GetRedNextToTheMiddle(test, 257, distance), red, 12);
		EXPECT_NEAR(GetRedNextToTheMiddle(test, 513, distance), red, 12);
	}
}

TEST(Bloom, AroundASinglePixel_IsWeak)
{
	constexpr float half_pixel = 1.0f / RenderedImage::size;
	ShiningSquareTest test(half_pixel, { 1000.0f, 1000.0f, 1000.0f });

	const RenderedImage image = test.Render();

	EXPECT_GT(image.Middle().r, 250);
	EXPECT_LT(image.At(0.2f, 0.0f).r, 20);
}

/* What the target that the light is added up in can not hold becomes infinite on some GPUs */
TEST(Bloom, AroundAnInfiniteLight_IsWhite)
{
	constexpr float infinity = std::numeric_limits<float>::infinity();
	for (const l3d::Antialiasing antialiasing : { l3d::Antialiasing::None, l3d::Antialiasing::Temporal })
	{
		ShiningSquareTest test(0.2f, { infinity, infinity, infinity });
		test.renderer.SetAntialiasing(test.ctx, antialiasing);

		const RenderedImage image = test.Render();

		ExpectNear(image.Middle(), white, 1);
		ExpectNear(image.At(0.3f, 0.0f), white, 1);
	}
}

TEST(Bloom, AroundLightThatIsNotANumber_IsNotThere)
{
	constexpr float not_a_number = std::numeric_limits<float>::quiet_NaN();
	ShiningSquareTest test(0.2f, { not_a_number, not_a_number, not_a_number });

	EXPECT_EQ(test.Render().At(0.3f, 0.0f), black);
}

TEST(Bloom, AfterResize_LooksTheSame)
{
	ShiningSquareTest test(0.2f, { 20.0f, 20.0f, 20.0f });
	ShiningSquareTest resized_test(0.2f, { 20.0f, 20.0f, 20.0f });
	resized_test.renderer.Resize(resized_test.ctx, 2 * RenderedImage::size, RenderedImage::size / 2);
	resized_test.renderer.Resize(resized_test.ctx, RenderedImage::size, RenderedImage::size);

	EXPECT_EQ(resized_test.Render().pixels, test.Render().pixels);
}

TEST(Bloom, InATinyImage_KeepsTheLight)
{
	constexpr float larger_than_the_image = 3.0f;
	ShiningSquareTest test(larger_than_the_image, { 20.0f, 20.0f, 20.0f });
	for (const u32 size : { 1u, 2u, 3u, 7u, 15u, 16u, 17u, 31u })
	{
		SCOPED_TRACE(testing::Message() << "size " << size);
		EXPECT_GT(GetRedNextToTheMiddle(test, size, 0.0f), 250);
	}
}

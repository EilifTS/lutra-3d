#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <cstdlib>
#include <vector>

namespace
{
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const lma::vec3 red{ 0.8f, 0.1f, 0.05f };
	const lma::vec3 green{ 0.05f, 0.7f, 0.1f };
	const l3d::Material mirror{ .base_color = white, .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Water black_water{ .height = -1.0f, .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = white * 1000.0f, .scattering = {} };
	constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);
	constexpr float sky_brightness = 0.2f;

	/* Things that glow under a dim sky, which look the same from everywhere. The camera is one unit above the floor. */
	struct ReflectionTest : SceneTest
	{
		ReflectionTest() { scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white * sky_brightness) }; }

		l3d::InstanceHandle AddSquareAt(const l3d::Transform& transform, const l3d::Material& material)
		{
			return scene.AddInstance({ .mesh = square, .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}

		l3d::InstanceHandle AddFloor(const l3d::Material& material = mirror)
		{
			return AddSquareAt({ .position = { 0.0f, -1.0f, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 50.0f }, material);
		}

		/* It faces the camera, with a side of 2 before the scale */
		l3d::InstanceHandle AddGlow(const lma::vec3& position, const lma::vec3& scale, const lma::vec3& color)
		{
			return AddSquareAt({ .position = position, .scale = scale }, { .base_color = {}, .roughness = 1.0f, .emissive = color });
		}

		RenderedImage RenderWithDistance(float reflection_distance)
		{
			scene.lighting.reflection_distance = reflection_distance;
			return Render();
		}

		l3d::MeshHandle square{ AddSquare(scene) };
	};

	/* Stands on the floor. The reflection is between these heights in the image. */
	const lma::vec3 wall_position{ 0.0f, 0.0f, -5.0f };
	constexpr float bottom_of_reflection = -0.6f;
	constexpr float top_of_reflection = -0.2f;
	constexpr float middle_of_reflection = -0.4f;
	constexpr float below_reflection = -0.8f;
}

TEST(Reflection, InAMirror_LooksLikeTheThingOnTheOtherSide)
{
	ReflectionTest test{};
	const l3d::InstanceHandle floor = test.AddFloor();
	test.AddGlow(wall_position, white, red);
	const RenderedImage image = test.Render();

	test.scene.RemoveInstance(floor);
	test.AddGlow({ wall_position.x(), -2.0f - wall_position.y(), wall_position.z() }, white, red);
	const RenderedImage expected = test.Render();

	for (const float x : { -0.15f, 0.0f, 0.15f, 0.3f })
	{
		for (const float y : { top_of_reflection - 0.05f, middle_of_reflection, bottom_of_reflection + 0.05f, below_reflection })
		{
			SCOPED_TRACE(testing::Message() << x << ", " << y);
			ExpectNear(image.At(x, y), expected.At(x, y), 2);
		}
	}
}

TEST(Reflection, InFog_FadesOnTheWholeWay)
{
	ReflectionTest test{};
	test.scene.lighting.sky = l3d::Sky::Uniform({});
	test.scene.fog = l3d::Fog{ .visibility = 15.0f, .height = 1000.0f };
	const l3d::InstanceHandle floor = test.AddFloor();
	test.AddGlow(wall_position, white, red);
	const Pixel pixel = test.Render().At(0.0f, middle_of_reflection);

	test.scene.RemoveInstance(floor);
	test.AddGlow({ wall_position.x(), -2.0f - wall_position.y(), wall_position.z() }, white, red);
	const Pixel expected = test.Render().At(0.0f, middle_of_reflection);

	ExpectNear(pixel, expected, 2);
}

TEST(Reflection, OfSomethingFurtherAwayThanTheDistance_IsNotThere)
{
	ReflectionTest test{};
	test.AddFloor();
	test.AddGlow(wall_position, white, red);

	const RenderedImage image = test.RenderWithDistance(1.0f);

	EXPECT_EQ(image.At(0.0f, middle_of_reflection), test.RenderSky(white * sky_brightness));
}

TEST(Reflection, WithoutDistance_IsOnlyOfTheSky)
{
	ReflectionTest test{};
	test.AddFloor();
	test.AddGlow(wall_position, white, red);

	const RenderedImage image = test.RenderWithDistance(0.0f);

	EXPECT_EQ(image.At(0.0f, middle_of_reflection), test.RenderSky(white * sky_brightness));
}

TEST(Reflection, OnARoughSurface_IsOnlyOfTheSky)
{
	ReflectionTest test{};
	test.AddFloor({ .base_color = white, .metallic = 1.0f, .roughness = 0.6f });
	test.AddGlow(wall_position, white, red);

	const RenderedImage image = test.RenderWithDistance(100.0f);

	EXPECT_EQ(image.pixels, test.RenderWithDistance(0.0f).pixels);
}

TEST(Reflection, OnARougherSurface_IsBlurrier)
{
	ReflectionTest test{};
	const l3d::InstanceHandle floor = test.AddFloor();
	test.AddGlow(wall_position + lma::vec3{ -2.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 1.0f }, { 0.8f, 0.0f, 0.0f });
	test.AddGlow(wall_position + lma::vec3{ 2.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 1.0f }, { 0.0f, 0.8f, 0.0f });
	const auto count_mixed_pixels = [](const RenderedImage& image)
	{
		int count = 0;
		for (int column = 0; column < static_cast<int>(RenderedImage::size); column++)
		{
			const Pixel pixel = image.At((2.0f * column + 1.0f) / RenderedImage::size - 1.0f, middle_of_reflection);
			count += pixel.r > 30 && pixel.g > 30 && pixel.b < 30 ? 1 : 0;
		}
		return count;
	};

	const int sharp_count = count_mixed_pixels(test.Render());
	test.scene.RemoveInstance(floor);
	test.AddFloor({ .base_color = white, .metallic = 1.0f, .roughness = 0.25f });
	const int blurry_count = count_mixed_pixels(test.Render());

	EXPECT_LE(sharp_count, 2);
	EXPECT_GE(blurry_count, sharp_count + 3);
}

TEST(Reflection, OfASurfaceAlone_ChangesNothing)
{
	ReflectionTest test{};
	const l3d::InstanceHandle square = test.AddSquareAt({}, mirror);
	for (const float angle : { 0.0f, 0.4f, 0.8f, 1.2f, 1.5f })
	{
		const l3d::Transform transform{ .position = { 0.0f, 0.0f, -3.0f }, .rotation = lma::quat::RotationZ(0.5f * angle) * lma::quat::RotationX(-angle), .scale = white * 2.0f };
		test.scene.SetTransform(square, transform.ToMatrix());

		const RenderedImage image = test.RenderWithDistance(100.0f);

		EXPECT_EQ(image.pixels, test.RenderWithDistance(0.0f).pixels) << "angle " << angle;
	}
}

TEST(Reflection, BehindSomethingCloseToTheCamera_GoesPastIt)
{
	ReflectionTest test{};
	test.AddFloor();
	test.AddGlow(wall_position, white, red);
	const Pixel expected = test.Render().At(0.0f, middle_of_reflection);

	/* It is between the camera and the way of the reflection, but does not touch that */
	test.AddGlow({ 0.0f, -0.2f, -1.0f }, white * 0.07f, green);
	const RenderedImage image = test.Render();

	EXPECT_GT(image.At(0.0f, -0.2f).g, image.At(0.0f, -0.2f).r);
	ExpectNear(image.At(0.0f, middle_of_reflection), expected, 1);
}

TEST(Reflection, OfTheOtherSideOfSomething_IsOnlyOfTheSky)
{
	ReflectionTest test{};
	test.AddSquareAt({ .position = { 0.0f, 0.0f, -5.0f }, .scale = white * 10.0f }, mirror);
	test.AddGlow({ 0.0f, 0.6f, -2.0f }, white * 0.2f, red);

	const RenderedImage image = test.RenderWithDistance(100.0f);

	EXPECT_EQ(image.pixels, test.RenderWithDistance(0.0f).pixels);
}

/* The image has little of what is seen in such a reflection, which would show up as thin pieces */
TEST(Reflection, TowardsTheCamera_IsOnlyOfTheSky)
{
	/* The pixels have to be small, since the wall is seen from the side */
	constexpr u32 size = 513;
	ReflectionTest test{};
	test.renderer.Resize(test.ctx, size, size);
	test.AddSquareAt({ .position = { 0.0f, 0.0f, -5.0f }, .scale = white * 10.0f }, mirror);
	const l3d::Transform wall_on_the_right{ .position = { 1.0f, 0.0f, -2.5f }, .rotation = lma::quat::RotationY(-quarter_turn), .scale = white * 1.5f };
	test.AddSquareAt(wall_on_the_right, { .base_color = {}, .roughness = 1.0f, .emissive = red });
	lgx::RenderTarget target(test.ctx, size, size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);
	std::vector<Pixel> pixels(size * size);
	lgx::Download(test.ctx, target, pixels.data());

	/* The wall itself is further to the right than its reflection */
	const Pixel sky = pixels[size * (size / 2) + size / 2];
	const Pixel reflection = pixels[size * (size / 2) + static_cast<u32>(0.57f * size)];
	const Pixel wall = pixels[size * (size / 2) + static_cast<u32>(0.75f * size)];
	EXPECT_EQ(reflection, sky);
	EXPECT_GT(wall.r, 2 * wall.g);
}

TEST(Reflection, WithTemporalAntialiasing_StaysInItsPlace)
{
	ReflectionTest test{};
	test.AddFloor();
	test.AddGlow(wall_position, white, red);
	const RenderedImage expected = test.Render();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	RenderedImage image{};
	for (int i = 0; i < 8; i++)
	{
		image = test.Render();
	}

	for (const float y : { top_of_reflection - 0.07f, middle_of_reflection, bottom_of_reflection + 0.07f, below_reflection })
	{
		SCOPED_TRACE(y);
		ExpectNear(image.At(0.0f, y), expected.At(0.0f, y), 2);
	}
}

TEST(Reflection, AfterResize_LooksTheSame)
{
	ReflectionTest test{};
	test.AddFloor();
	test.AddGlow(wall_position, white, red);
	const RenderedImage expected = test.Render();

	test.renderer.Resize(test.ctx, 2 * RenderedImage::size, 2 * RenderedImage::size);
	test.renderer.Resize(test.ctx, RenderedImage::size, RenderedImage::size);
	const RenderedImage image = test.Render();

	EXPECT_EQ(image.pixels, expected.pixels);
}

TEST(Reflection, OnWater_IsAsStrongAsThatOfASkyWithTheSameColor)
{
	ReflectionTest test{};
	test.scene.water = black_water;
	const l3d::InstanceHandle wall = test.AddGlow(wall_position, white, red * 5.0f);
	const RenderedImage image = test.Render();
	test.scene.RemoveInstance(wall);
	const Pixel only_sky = test.Render().At(0.0f, below_reflection);

	test.scene.lighting.sky = l3d::Sky::Uniform(red * 5.0f);
	const Pixel expected = test.Render().At(0.0f, middle_of_reflection);

	EXPECT_GT(expected.r, 30);
	ExpectNear(image.At(0.0f, middle_of_reflection), expected, 2);
	ExpectNear(image.At(0.0f, below_reflection), only_sky, 1);
}

TEST(Reflection, OnWaterWithoutDistance_IsOnlyOfTheSky)
{
	ReflectionTest test{};
	test.scene.water = black_water;
	const l3d::InstanceHandle wall = test.AddGlow(wall_position, white, red * 5.0f);
	const Pixel pixel = test.RenderWithDistance(0.0f).At(0.0f, middle_of_reflection);

	test.scene.RemoveInstance(wall);
	const Pixel expected = test.Render().At(0.0f, middle_of_reflection);

	EXPECT_EQ(pixel, expected);
}

TEST(Reflection, OfTheGroundUnderWater_IsOnlyOfTheSky)
{
	ReflectionTest test{};
	const l3d::Transform ceiling{ .position = { 0.0f, 1.0f, 0.0f }, .rotation = lma::quat::RotationX(quarter_turn), .scale = white * 50.0f };
	test.AddSquareAt(ceiling, mirror);
	const l3d::Transform ground{ .position = { 0.0f, -2.0f, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 50.0f };
	test.AddSquareAt(ground, { .base_color = {}, .roughness = 1.0f, .emissive = red });
	const Pixel ground_in_mirror = test.Render().At(0.0f, 0.5f);

	test.scene.water = black_water;
	const Pixel pixel = test.Render().At(0.0f, 0.5f);

	EXPECT_GT(ground_in_mirror.r, 2 * ground_in_mirror.g);
	EXPECT_EQ(pixel, test.RenderWithDistance(0.0f).At(0.0f, 0.5f));
}

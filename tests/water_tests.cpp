#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace
{
	constexpr float quarter_turn = 0.5f * static_cast<float>(lma::pi);
	constexpr float refractive_index = 1.33f;
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Lighting no_light{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };

	/* What is left of the light that goes straight through the surface, which reflects a little of it */
	constexpr float share_through_surface = 0.98f;

	const l3d::Water clear_water{ .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = {} };
	const l3d::Water black_water{ .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = white * 1000.0f, .scattering = {} };

	const l3d::Water wavy_black_water{ .wind_direction = { 1.0f, 0.0f }, .wave_height = 0.15f, .wave_length = 2.5f, .absorption = white * 1000.0f, .scattering = {} };

	/* The camera is above the water at a height of 0, and looks straight down with positive x to the right */
	struct WaterTest : SceneTest
	{
		explicit WaterTest(const l3d::Water& water, const l3d::Lighting& lighting = no_light)
		{
			scene.water = water;
			scene.lighting = lighting;
			camera.position = { 0.0f, 4.0f, 0.0f };
			camera.rotation = lma::quat::RotationX(-quarter_turn);
		}

		/* A square that faces up, with a side of 2 before the scale */
		l3d::InstanceHandle AddGlow(const lma::vec3& position, const lma::vec3& scale, const lma::vec3& color, l3d::Transparency transparency = l3d::Transparency::None)
		{
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .emissive = color, .transparency = transparency });
			const l3d::Transform transform{ .position = position, .rotation = lma::quat::RotationX(-quarter_turn), .scale = scale };
			return scene.AddInstance({ .mesh = square, .material = material, .transform = transform.ToMatrix() });
		}

		void AddGround(float height, const lma::vec3& color) { AddGlow({ 0.0f, height, 0.0f }, white * 100.0f, color); }

		/* What something without water that gives off this light looks like */
		Pixel RenderColor(const lma::vec3& color)
		{
			const std::optional<l3d::Water> water = std::exchange(scene.water, std::nullopt);
			const Pixel pixel = RenderSky(color);
			scene.water = water;
			return pixel;
		}

		RenderedImage RenderAt(double time)
		{
			scene.water->time = time;
			return Render();
		}

		l3d::MeshHandle square{ AddSquare(scene) };
	};

	constexpr float pixel_size = 1.0f / 16.0f;

	/* Waves right below the camera, which is so far away that all of them are seen from about the same direction. They are
	   brightest where they face the sun, which is behind the camera. */
	struct WavesFromAboveTest : WaterTest
	{
		explicit WavesFromAboveTest(float field_of_view_in_degrees = 20.0f) : WaterTest(wavy_black_water)
		{
			scene.lighting.sun = { .direction = { 0.0f, -1.0f, 0.0f }, .illuminance = white * 10.0f, .shadow_distance = 0.0f };
			camera.vertical_field_of_view = lma::Angle::FromDegrees(field_of_view_in_degrees);
			camera.position.y() = 0.5f * pixel_size * RenderedImage::size / std::tan(0.5f * camera.vertical_field_of_view.ToRadians());
		}
	};

	/* The average over a part of the images, where the first one is moved to the left */
	float GetDifference(const RenderedImage& moved, const RenderedImage& image, int columns = 0)
	{
		constexpr int size = RenderedImage::size;
		constexpr int border = 12;
		int sum = 0;
		for (int row = border; row < size - border; row++)
		{
			for (int column = border; column < size - border; column++)
			{
				sum += std::abs(moved.pixels[row * size + column + columns].r - image.pixels[row * size + column].r);
			}
		}
		return static_cast<float>(sum) / ((size - 2 * border) * (size - 2 * border));
	}
}

TEST(Water, ClearAndFlat_ShowsTheGroundThroughTheSurface)
{
	WaterTest test{ clear_water };
	test.AddGround(-2.0f, { 0.5f, 0.3f, 0.1f });

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderColor(lma::vec3{ 0.5f, 0.3f, 0.1f } * share_through_surface), 1);
}

TEST(Water, ClearUnderAUniformSky_LooksLikeTheSkyFromEveryAngle)
{
	const l3d::Lighting lighting{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white * 0.4f) };
	WaterTest test{ clear_water, lighting };
	test.camera.rotation = lma::quat::RotationX(-0.4f * quarter_turn);

	const RenderedImage image = test.Render();

	const Pixel sky = test.RenderColor(white * 0.4f);
	for (const Pixel& pixel : image.pixels)
	{
		ExpectNear(pixel, sky, 1);
	}
}

TEST(Water, Absorption_LosesTheSameShareOfEachColorForEveryMeter)
{
	WaterTest test{ { .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = { 0.2f, 0.05f, 0.0f }, .scattering = {} } };
	const l3d::InstanceHandle ground = test.AddGlow({ 0.0f, -1.0f, 0.0f }, white * 100.0f, white * 0.8f);
	const lma::vec3 absorption = test.scene.water->absorption;

	for (const float depth : { 1.0f, 3.0f })
	{
		const l3d::Transform transform{ .position = { 0.0f, -depth, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 100.0f };
		test.scene.SetTransform(ground, transform.ToMatrix());

		const Pixel pixel = test.Render().Middle();

		/* The light goes down to the ground, a little to the side, and straight up again */
		const float way = depth / 0.83f + depth;
		const lma::vec3 expected{ std::exp(-absorption.x() * way), std::exp(-absorption.y() * way), 1.0f };
		ExpectNear(pixel, test.RenderColor(expected * (0.8f * share_through_surface)), 1);
	}
}

TEST(Water, DeepAndMurky_SendsBackAPartOfTheSunlight)
{
	/* The same for any amount of scattering, since the light only gets less deep with more */
	for (const float scattering : { 0.5f, 5.0f })
	{
		WaterTest test{ { .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = white * scattering } };
		test.scene.lighting.sun = { .direction = { 0.0f, -1.0f, 3.0f }, .illuminance = white * 20.0f };

		const Pixel pixel = test.Render().Middle();

		/* A meter further down there is less light by the share that is scattered on the slanted way down and on the way up.
		   It goes equally in all directions, which add up to 4 pi. */
		const float cosine = 1.0f / std::hypot(1.0f, 3.0f);
		const float cosine_in_water = std::sqrt(1.0f - (1.0f - cosine * cosine) / (refractive_index * refractive_index));
		const float share_that_enters = 0.98f * (1.0f - std::pow(1.0f - cosine, 5.0f));
		const float illuminance = 20.0f * share_that_enters * cosine;
		const float expected = share_through_surface * illuminance / (4.0f * static_cast<float>(lma::pi) * (cosine_in_water + 1.0f));
		ExpectNear(pixel, test.RenderColor(white * expected), 2);
	}
}

TEST(Water, DeepAndMurky_SendsBackAPartOfTheSkylight)
{
	WaterTest test{ { .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = white } };
	/* The sun is below the horizon, so there is no light from it */
	test.scene.lighting = { .sun = { .direction = { 0.0f, 1.0f, 0.3f }, .illuminance = white * 5.0f }, .sky = l3d::Sky::Uniform(white) };
	const Pixel murky = test.Render().Middle();

	test.scene.water = black_water;
	const Pixel black = test.Render().Middle();

	/* As much as from a light with this illuminance, since the light of a white sky adds up to pi */
	const float expected = share_through_surface / (4.0f * (0.83f + 1.0f));
	ExpectNear(black, test.RenderColor(white * (1.0f - share_through_surface)), 1);
	ExpectNear(murky, test.RenderColor(white * (1.0f - share_through_surface + expected)), 1);
}

TEST(Water, ShallowAndMurky_SendsBackLessThanDeepWater)
{
	/* The ground is black, also in its reflections. The camera looks past the reflection of the sun in the water. */
	WaterTest test{ { .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = white * 0.4f } };
	test.scene.lighting.sun = { .direction = { 0.0f, -1.0f, 0.0f }, .illuminance = white * 12.0f, .shadow_distance = 0.0f };
	test.camera.rotation = lma::quat::RotationX(-0.8f * quarter_turn);
	const l3d::Transform transform{ .position = { 0.0f, -1.0f, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 100.0f };
	const l3d::MaterialHandle black = test.scene.AddMaterial({ .base_color = {}, .metallic = 1.0f });
	test.scene.AddInstance({ .mesh = test.square, .material = black, .transform = transform.ToMatrix() });

	const Pixel pixel = test.Render().Middle();

	const float sine = std::sin(0.2f * quarter_turn) / refractive_index;
	const float cosine = std::sqrt(1.0f - sine * sine);
	const float in_deep_water = share_through_surface * 0.98f * 12.0f / (4.0f * static_cast<float>(lma::pi) * (1.0f + cosine));
	const float share_of_that = 1.0f - std::exp(-0.4f * (1.0f + 1.0f / cosine));
	ExpectNear(pixel, test.RenderColor(white * (in_deep_water * share_of_that)), 2);
}

TEST(Water, AtAnAngle_BendsTheLight)
{
	/* The middle of the image looks down at 45 degrees */
	WaterTest test{ clear_water };
	test.scene.water->absorption = white * 0.05f;
	test.camera.rotation = lma::quat::RotationX(-0.5f * quarter_turn);
	constexpr float depth = 3.0f;
	const float sine_in_water = std::sqrt(0.5f) / refractive_index;
	const float bent_distance = 4.0f + depth * sine_in_water / std::sqrt(1.0f - sine_in_water * sine_in_water);
	const float straight_distance = 4.0f + depth;
	const lma::vec3 strip{ 100.0f, 0.2f, 1.0f };
	test.AddGround(-depth - 0.01f, { 0.0f, 0.0f, 0.3f });
	test.AddGlow({ 0.0f, -depth, -bent_distance }, strip, { 0.0f, 0.8f, 0.0f });
	test.AddGlow({ 0.0f, -depth, -straight_distance }, strip, { 0.5f, 0.0f, 0.0f });

	const Pixel with_water = test.Render().Middle();
	test.scene.water.reset();
	const Pixel without_water = test.Render().Middle();

	EXPECT_GT(with_water.g, 150) << with_water;
	EXPECT_LT(with_water.r, 40) << with_water;
	EXPECT_GT(without_water.r, 150) << without_water;
}

TEST(Water, SomethingBetweenTheSurfaceAndTheGround_IsSeenOnce)
{
	WaterTest test{ clear_water };
	test.camera.rotation = lma::quat::RotationX(-0.5f * quarter_turn);
	test.AddGround(-6.0f, { 0.0f, 0.0f, 0.3f });
	test.AddGlow({ 0.0f, -1.0f, -5.0f }, white * 0.7f, { 0.5f, 0.0f, 0.0f });

	const RenderedImage image = test.Render();

	int edge_count = 0;
	bool was_red = false;
	for (u32 row = 0; row < RenderedImage::size; row++)
	{
		const bool is_red = image.pixels[row * RenderedImage::size + RenderedImage::size / 2].r > 60;
		edge_count += is_red != was_red ? 1 : 0;
		was_red = is_red;
	}
	EXPECT_EQ(edge_count, 2);
}

/* The shore on the side of the camera, where the ground falls away behind an edge that is a little below the surface */
TEST(Water, BankThatFallsAwayFromTheCamera_GetsDarkerWithTheDistance)
{
	WaterTest test{ clear_water };
	test.scene.water->absorption = white * 0.3f;
	test.camera.rotation = lma::quat::RotationX(-0.42f * quarter_turn);
	test.camera.vertical_field_of_view = lma::Angle::FromDegrees(20.0f);
	test.AddGround(-8.0f, {});
	constexpr float half_length = 6.0f;
	constexpr float slope = 0.15f;
	const lma::vec3 edge{ 0.0f, -0.3f, -5.0f };
	const lma::vec3 middle = edge + lma::vec3{ 0.0f, std::sin(slope), std::cos(slope) } * half_length;
	const l3d::Transform transform{ .position = middle, .rotation = lma::quat::RotationX(-quarter_turn - slope), .scale = white * half_length };
	const l3d::MaterialHandle sand = test.scene.AddMaterial({ .base_color = {}, .emissive = white * 0.8f });
	test.scene.AddInstance({ .mesh = test.square, .material = sand, .transform = transform.ToMatrix() });

	const RenderedImage image = test.Render();

	const auto brightness_at = [&](u32 row) { return image.pixels[row * RenderedImage::size + RenderedImage::size / 2].r; };
	for (u32 row = 1; row < RenderedImage::size; row++)
	{
		EXPECT_LE(brightness_at(row - 1), brightness_at(row) + 2) << "row " << row;
	}
}

TEST(Water, SomethingAboveTheSurface_IsNotSeenInTheWater)
{
	/* A post right behind where the light of the lower half of the image goes into the water. With waves the bent light would
	   otherwise find it. */
	WaterTest test{ clear_water };
	test.scene.water->wave_height = 0.4f;
	test.scene.water->wave_length = 6.0f;
	test.AddGround(-3.0f, { 0.0f, 0.0f, 0.3f });
	test.AddGlow({ 1.0f, 0.8f, 0.0f }, white, { 0.5f, 0.0f, 0.0f });
	const RenderedImage with_water = test.Render();

	test.scene.water.reset();
	const RenderedImage without_water = test.Render();

	for (size_t i = 0; i < with_water.pixels.size(); i++)
	{
		EXPECT_EQ(with_water.pixels[i].r > 20, without_water.pixels[i].r > 20) << "pixel " << i;
	}
}

TEST(Water, BelowTheGround_IsHidden)
{
	WaterTest test{ black_water };
	test.scene.water->height = -1.0f;
	test.AddGround(0.0f, { 0.5f, 0.3f, 0.1f });

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderColor({ 0.5f, 0.3f, 0.1f }), 0);
}

TEST(Water, FromBelow_IsNotSeen)
{
	WaterTest test{ black_water, { .sky = l3d::Sky::Uniform(white * 0.5f) } };
	test.camera.position = { 0.0f, -1.0f, 0.0f };
	test.camera.rotation = lma::quat::RotationX(0.3f);

	const RenderedImage image = test.Render();

	const Pixel sky = test.RenderColor(white * 0.5f);
	for (const Pixel& pixel : image.pixels)
	{
		ExpectNear(pixel, sky, 0);
	}
}

TEST(Water, FarAway_GoesUpToTheHorizon)
{
	const l3d::Lighting lighting{ .sun = { .illuminance = {} }, .sky = { .zenith = white, .horizon = white, .ground = { 1.0f, 0.0f, 0.0f } } };
	for (const float height : { 0.1f, 4.0f, 300.0f })
	{
		WaterTest test{ black_water, lighting };
		test.camera.position = { 0.0f, height, 0.0f };
		test.camera.rotation = {};

		const RenderedImage image = test.Render();

		/* At the horizon it reflects all of the light, and less towards the bottom of the image */
		constexpr u32 size = RenderedImage::size;
		const Pixel sky = test.RenderColor(white);
		ExpectNear(image.pixels[(size / 2 - 1) * size + size / 2], sky, 1);
		ExpectNear(image.pixels[(size / 2 + 1) * size + size / 2], sky, 25);
		EXPECT_LT(image.At(0.0f, -0.9f).g, 120);
		for (const Pixel& pixel : image.pixels)
		{
			EXPECT_NEAR(pixel.r, pixel.g, 1) << "The color of the ground is seen from a height of " << height;
		}
	}
}

TEST(Water, ZoomedIn_GoesUpToTheHorizon)
{
	/* Waves reflect less light than there is in the sky, even at the horizon */
	WaterTest test{ wavy_black_water, { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white) } };
	test.camera.vertical_field_of_view = lma::Angle::FromDegrees(0.5f);
	test.camera.rotation = {};

	const RenderedImage image = test.Render();

	const Pixel sky = test.RenderColor(white);
	EXPECT_LT(image.At(0.0f, -0.06f).g, sky.g - 10);
	ExpectNear(image.At(0.0f, 0.06f), sky, 0);
}

TEST(Water, WithTheCameraAtTheHeightOfTheSurface_HasWavesInFrontOfIt)
{
	/* The camera is below the surface at the top of a wave, and above it otherwise */
	WaterTest test{ wavy_black_water, { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white) } };
	test.camera.position = {};
	test.camera.rotation = {};
	const Pixel sky = test.RenderColor(white);

	int images_with_waves = 0;
	for (int i = 0; i < 6; i++)
	{
		images_with_waves += test.RenderAt(0.7 * i).At(0.0f, -0.05f) == sky ? 0 : 1;
	}

	EXPECT_GE(images_with_waves, 1);
}

TEST(Water, OnTheSideOfAWaveTowardsTheSun_IsBrighter)
{
	/* A red sheet hides the lower half of the waves. What is left of each goes down on the right, where the sun is. */
	WavesFromAboveTest test{};
	test.scene.lighting.sun.direction = { -0.4f, -1.0f, 0.0f };
	test.AddGround(0.0f, { 1.0f, 0.0f, 0.0f });
	const auto is_water = [](const Pixel& pixel) { return pixel.r <= pixel.g + 2; };

	int brightness_on_the_right = 0;
	int brightness_on_the_left = 0;
	for (int i = 0; i < 8; i++)
	{
		const RenderedImage image = test.RenderAt(5.0 * i);
		for (u32 row = 0; row < RenderedImage::size; row++)
		{
			const Pixel* const pixels = &image.pixels[row * RenderedImage::size];
			for (u32 start = 0; start < RenderedImage::size;)
			{
				u32 end = start;
				while (end < RenderedImage::size && is_water(pixels[end]))
				{
					end++;
				}
				const bool is_whole_wave = start > 0 && end < RenderedImage::size && end - start >= 8;
				for (u32 column = 0; is_whole_wave && column < (end - start) / 2; column++)
				{
					brightness_on_the_left += pixels[start + column].g;
					brightness_on_the_right += pixels[end - 1 - column].g;
				}
				start = end + 1;
			}
		}
	}

	EXPECT_GT(brightness_on_the_right, 1.2f * brightness_on_the_left);
}

TEST(Water, WithTheSunBehindSomething_HasItsShadow)
{
	/* The sun shines straight down on a cover that is above the left half of the image, and out of the view on top of it */
	WaterTest test{ { .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = white } };
	test.scene.lighting.sun = { .direction = { 0.0f, -1.0f, 0.0f }, .illuminance = white * 5.0f };
	test.AddGlow({ -10.0f, 6.0f, 0.0f }, white * 10.0f, {});

	const RenderedImage image = test.Render();

	const Pixel black{ 0, 0, 0, 255 };
	EXPECT_EQ(image.At(-0.5f, 0.0f), black);
	EXPECT_GT(image.At(0.5f, 0.0f).g, 100);
}

TEST(Water, WithTheSunInTheReflection_IsVeryBrightThere)
{
	WaterTest test{ black_water };
	test.scene.lighting.sun = { .direction = { 0.5f, -1.0f, 0.0f }, .illuminance = white * 5.0f, .shadow_distance = 0.0f };

	const RenderedImage image = test.Render();

	/* The light is mirrored at a quarter of the way to the left edge, since the camera looks 90 degrees wide */
	EXPECT_EQ(image.At(-0.5f, 0.0f).g, 255);
	EXPECT_LT(image.At(0.5f, 0.0f).g, 5);
}

TEST(Water, WithTheSunInTheReflection_IsDarkInTheShadowOfSomething)
{
	WaterTest test{ black_water };
	test.scene.lighting.sun = { .direction = { 0.5f, -1.0f, 0.0f }, .illuminance = white * 5.0f };
	test.AddGlow({ -6.0f, 8.0f, 0.0f }, white, {});

	const RenderedImage image = test.Render();

	EXPECT_LT(image.At(-0.5f, 0.0f).g, 5);
}

TEST(Water, WithLamps_ReflectsEachWhereItIs)
{
	/* Away from the origin, with small waves that spread the reflections over many pixels */
	WaterTest test{ wavy_black_water };
	test.scene.water->height = 20.0f;
	test.scene.water->wave_height = 0.02f;
	test.camera.position = { 100.0f, 24.0f, -50.0f };
	test.scene.AddLight(l3d::PointLight{ .position = { 97.0f, 24.0f, -50.0f }, .intensity = { 10.0f, 0.0f, 0.0f }, .range = 50.0f });
	test.scene.AddLight(l3d::PointLight{ .position = { 103.0f, 24.0f, -50.0f }, .intensity = { 0.0f, 10.0f, 0.0f }, .range = 50.0f });

	const RenderedImage image = test.Render();

	int red_on_the_left = 0;
	int red_on_the_right = 0;
	int green_on_the_left = 0;
	int green_on_the_right = 0;
	for (size_t i = 0; i < image.pixels.size(); i++)
	{
		const bool is_left = i % RenderedImage::size < RenderedImage::size / 2;
		(is_left ? red_on_the_left : red_on_the_right) += image.pixels[i].r;
		(is_left ? green_on_the_left : green_on_the_right) += image.pixels[i].g;
	}
	EXPECT_GT(red_on_the_left, 1000);
	EXPECT_GT(red_on_the_left, 5 * red_on_the_right);
	EXPECT_GT(green_on_the_right, 1000);
	EXPECT_GT(green_on_the_right, 5 * green_on_the_left);
}

TEST(Water, WithSomethingTransparent_IsBehindWhatIsAboveIt_AndHidesWhatIsBelow)
{
	WaterTest test{ black_water };
	test.AddGlow({ -2.0f, 1.0f, 0.0f }, white, white * 0.5f, l3d::Transparency::Fade);
	test.AddGlow({ 2.0f, -1.0f, 0.0f }, white, white * 0.5f, l3d::Transparency::Fade);

	const RenderedImage image = test.Render();

	EXPECT_GT(image.At(-0.6f, 0.0f).g, 100);
	EXPECT_EQ(image.At(0.4f, 0.0f).g, 0);
}

TEST(Water, WaveHeight_IsFourTimesTheStandardDeviationOfTheSurface)
{
	/* The water covers a glowing wall up to the height of the waves there, which each column of the image has once */
	WaterTest test{ wavy_black_water };
	test.scene.water->wave_height = 0.8f;
	test.scene.water->wave_length = 10.0f;
	test.camera.rotation = {};
	constexpr float wall_distance = 6.0f;
	constexpr float size_of_a_pixel_on_the_wall = 2.0f * wall_distance / RenderedImage::size;
	const l3d::Transform wall{ .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * 50.0f };
	test.scene.AddInstance({ .mesh = test.square, .material = test.scene.AddMaterial({ .base_color = {}, .emissive = white }), .transform = wall.ToMatrix() });

	double sum = 0.0;
	double sum_of_squares = 0.0;
	int count = 0;
	for (int i = 0; i < 12; i++)
	{
		const RenderedImage image = test.RenderAt(7.3 * i);
		for (u32 column = 0; column < RenderedImage::size; column++)
		{
			u32 row = 0;
			while (row < RenderedImage::size && image.pixels[row * RenderedImage::size + column].g > 128)
			{
				row++;
			}
			const float height = 4.0f + size_of_a_pixel_on_the_wall * (0.5f * RenderedImage::size - row);
			sum += height;
			sum_of_squares += height * height;
			count++;
		}
	}

	const double average = sum / count;
	const double standard_deviation = std::sqrt(sum_of_squares / count - average * average);
	EXPECT_NEAR(average, 0.0, 0.1);
	EXPECT_NEAR(4.0 * standard_deviation, 0.8, 0.16);
}

/* The parts of steep waves that are above and below the height without waves, seen from above with the sun behind the camera */
struct TopsAndBottoms
{
	int top_count{};
	int bottom_count{};
	float brightness_of_tops{};
	float brightness_of_bottoms{};
};

static TopsAndBottoms render_tops_and_bottoms()
{
	WavesFromAboveTest test{};
	test.scene.water->wind_speed = 0.0f;
	test.scene.water->wave_height = 0.25f;

	/* A sheet at the height without waves hides the bottoms */
	constexpr int image_count = 12;
	constexpr double time_step = 5.0;
	std::vector<RenderedImage> images{};
	for (int i = 0; i < image_count; i++)
	{
		images.push_back(test.RenderAt(time_step * i));
	}
	test.AddGround(0.0f, { 1.0f, 0.0f, 0.0f });

	TopsAndBottoms result{};
	for (int i = 0; i < image_count; i++)
	{
		const RenderedImage image_with_sheet = test.RenderAt(time_step * i);
		for (size_t pixel = 0; pixel < image_with_sheet.pixels.size(); pixel++)
		{
			const bool is_top = image_with_sheet.pixels[pixel] == images[i].pixels[pixel];
			(is_top ? result.top_count : result.bottom_count)++;
			(is_top ? result.brightness_of_tops : result.brightness_of_bottoms) += images[i].pixels[pixel].g;
		}
	}
	result.brightness_of_tops /= static_cast<float>(result.top_count);
	result.brightness_of_bottoms /= static_cast<float>(result.bottom_count);
	return result;
}

TEST(Water, TopsOfTheWaves_AreNarrowerThanTheBottoms)
{
	const TopsAndBottoms result = render_tops_and_bottoms();

	EXPECT_LT(1.25f * result.top_count, result.bottom_count);
}

TEST(Water, TopsOfTheWaves_AreSteeperThanTheBottoms)
{
	const TopsAndBottoms result = render_tops_and_bottoms();

	EXPECT_LT(1.2f * result.brightness_of_tops, result.brightness_of_bottoms);
}

TEST(Water, WithTime_WavesGoWhereTheWindBlows)
{
	/* The longest waves move by about two pixels, and the shorter ones by less */
	for (const double start : { 3.0, 100000000.0 })
	{
		WavesFromAboveTest test{};
		const RenderedImage before = test.RenderAt(start);
		const RenderedImage at_the_same_time = test.RenderAt(start);

		const RenderedImage after = test.RenderAt(start + 0.06);

		EXPECT_EQ(before.pixels, at_the_same_time.pixels);
		EXPECT_LT(GetDifference(after, before, 1), 0.8f * GetDifference(after, before));
		EXPECT_LT(GetDifference(after, before, 1), 0.5f * GetDifference(after, before, -1));
	}
}

/* How much an image changes over two pixels, along x and along y */
static lma::vec2 get_change_along_each_side(const RenderedImage& image)
{
	constexpr u32 size = RenderedImage::size;
	constexpr u32 distance = 2;
	lma::vec2 change{ 0.0f, 0.0f };
	for (u32 row = 0; row + distance < size; row++)
	{
		for (u32 column = 0; column + distance < size; column++)
		{
			const u32 index = row * size + column;
			change.x() += static_cast<float>(std::abs(image.pixels[index + distance].r - image.pixels[index].r));
			change.y() += static_cast<float>(std::abs(image.pixels[index + distance * size].r - image.pixels[index].r));
		}
	}
	return change;
}

TEST(Water, WindDirection_IsTheWayAcrossTheWaves)
{
	WavesFromAboveTest test{};
	test.scene.water->wind_speed = 0.0f;

	const lma::vec2 change_with_wind_along_x = get_change_along_each_side(test.RenderAt(3.0));
	test.scene.water->wind_direction = { 0.0f, 1.0f };
	const RenderedImage image = test.RenderAt(3.0);
	test.scene.water->wind_direction = { 0.0f, 5.0f };
	const RenderedImage image_with_longer_direction = test.RenderAt(3.0);

	const lma::vec2 change_with_wind_along_z = get_change_along_each_side(image);
	EXPECT_GT(change_with_wind_along_x.x(), 1.2f * change_with_wind_along_x.y());
	EXPECT_GT(change_with_wind_along_z.y(), 1.2f * change_with_wind_along_z.x());
	EXPECT_EQ(image.pixels, image_with_longer_direction.pixels);
}

TEST(Water, WindSpeed_MakesTheSurfaceAsSteepAsMeasuredAtSea)
{
	for (const float wind_speed : { 3.0f, 6.0f, 12.0f })
	{
		/* All waves are much smaller than a pixel, and the sun is right behind the camera. The share of the surface that
		   reflects it there is 1 / (pi * slope_variance). */
		WavesFromAboveTest test{};
		test.scene.water->wave_height = 0.0f;
		test.scene.water->wave_length = 20.0f;
		test.scene.water->wind_speed = wind_speed;
		test.camera.position.y() = 100000.0f;

		const Pixel pixel = test.Render().Middle();

		const float measured_slope_variance = 0.003f + 0.00512f * wind_speed;
		const auto get_reflected_light = [&](float slope_variance) { return 10.0f * 0.02f / (4.0f * static_cast<float>(lma::pi) * slope_variance); };
		EXPECT_LT(pixel.g, test.RenderColor(white * get_reflected_light(0.75f * measured_slope_variance)).g);
		EXPECT_GT(pixel.g, test.RenderColor(white * get_reflected_light(1.25f * measured_slope_variance)).g);
	}
}

TEST(Water, SeenFromAnotherPlace_HasTheWavesInTheSamePlaces)
{
	/* The distance is a number that a float can have so far away from the origin too */
	constexpr int columns = 8;
	for (const float start : { 0.0f, 1000000.0f })
	{
		WavesFromAboveTest test{};
		test.camera.position.x() = start;
		test.camera.position.z() = start;
		const RenderedImage before = test.RenderAt(3.0);

		test.camera.position.x() += columns * pixel_size;
		const RenderedImage after = test.RenderAt(3.0);

		EXPECT_LT(GetDifference(after, before, -columns), 0.35f * GetDifference(after, before));
	}
}

/* How far an image with temporal antialiasing is from one without it, after some images with these steps between them */
static float get_difference_by_antialiasing(double time_step, const lma::vec3& camera_step)
{
	/* From far away, since the reflections would move over the water with a camera that is close */
	constexpr int image_count = 16;
	WavesFromAboveTest test{ 1.0f };
	const lma::vec3 last_position = test.camera.position;
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	RenderedImage smooth{};
	for (int i = 1; i <= image_count; i++)
	{
		test.camera.position = last_position + camera_step * static_cast<float>(i - image_count);
		smooth = test.RenderAt(3.0 + time_step * (i - image_count));
	}

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::None);
	return GetDifference(smooth, test.RenderAt(3.0));
}

TEST(Water, WithTemporalAntialiasing_ShowsMovingWavesAsWithout)
{
	/* Every wave has another speed, so the images before this one do not fit */
	EXPECT_LT(get_difference_by_antialiasing(1.0 / 60.0, {}), 0.5f);
}

TEST(Water, WithTemporalAntialiasing_SmoothsWavesThatStandStill)
{
	EXPECT_GT(get_difference_by_antialiasing(0.0, {}), 2.0f);
}

TEST(Water, WithTemporalAntialiasing_StaysSharpWhenTheCameraMoves)
{
	EXPECT_LT(get_difference_by_antialiasing(0.0, { 2.6f * pixel_size, 0.0f, 1.3f * pixel_size }), 14.0f);
}

TEST(Water, WithTemporalAntialiasing_DoesNotFlickerAtTheHorizon)
{
	WaterTest test{ wavy_black_water, { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white) } };
	test.scene.water->wave_height = 0.5f;
	test.camera.position.y() = 30.0f;
	test.camera.rotation = lma::quat::RotationX(0.007f);
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	for (int i = 0; i < 20; i++)
	{
		test.RenderAt(i / 60.0);
	}

	RenderedImage last_image = test.RenderAt(20.0 / 60.0);
	for (int i = 21; i < 26; i++)
	{
		const RenderedImage image = test.RenderAt(i / 60.0);
		constexpr u32 size = RenderedImage::size;
		for (u32 row = size / 2 - 1; row <= size / 2 + 1; row++)
		{
			EXPECT_NEAR(image.pixels[row * size + size / 2].g, last_image.pixels[row * size + size / 2].g, 12);
		}
		last_image = image;
	}
}

TEST(Water, AfterResize_LooksLikeWithoutIt)
{
	const auto add_ground = [](WaterTest& test)
	{
		test.scene.water->absorption = {};
		test.AddGround(-1.0f, white * 0.2f);
	};
	WavesFromAboveTest test_without_resize{};
	add_ground(test_without_resize);
	const RenderedImage expected = test_without_resize.Render();
	WavesFromAboveTest test{};
	add_ground(test);

	test.renderer.Resize(test.ctx, 20, 30);
	lgx::RenderTarget small_target(test.ctx, 20, 30);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, small_target.DefaultView());
	lgx::SubmitAndWait(test.ctx, cmd_buf);
	test.renderer.Resize(test.ctx, RenderedImage::size, RenderedImage::size);

	EXPECT_EQ(test.Render().pixels, expected.pixels);
}

TEST(Water, OfTwoScenesInOneCommandBuffer_IsThatOfEach)
{
	WavesFromAboveTest test{};
	const RenderedImage expected = test.RenderAt(3.0);
	l3d::Scene other_scene{ test.ctx, l3d::PipelineCreation::OnFirstUse };
	other_scene.lighting = test.scene.lighting;
	other_scene.water = black_water;
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::RenderTarget other_target(test.ctx, RenderedImage::size, RenderedImage::size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	other_scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	test.renderer.Render(cmd_buf, other_scene, test.camera, other_target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	cmd_buf.Barrier(other_target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	EXPECT_EQ(DownloadImage(test.ctx, target).pixels, expected.pixels);
	EXPECT_GT(GetDifference(DownloadImage(test.ctx, other_target), expected), 10.0f);
}

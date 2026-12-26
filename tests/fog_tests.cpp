#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
	constexpr float infinite = std::numeric_limits<float>::infinity();
	constexpr float quarter_turn = 0.5f * static_cast<float>(lma::pi);
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Sun no_sun{ .illuminance = {} };

	/* The share of the light that gets through the fog, for a way that it is as thick as it gets on */
	float get_transmittance(const l3d::Fog& fog, float distance)
	{
		return std::pow(0.02f, distance / fog.visibility);
	}

	/* In the dark, where fog only hides things */
	struct FogTest : SceneTest
	{
		FogTest() { scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({}) }; }

		l3d::InstanceHandle AddSquareWith(const l3d::Material& material, const l3d::Transform& transform)
		{
			return scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}
	};
}

TEST(Fog, AtTheVisibility_LetsTwoPercentOfTheLightThrough)
{
	FogTest test{};
	test.AddSquareWith({ .base_color = {}, .emissive = white * 2.0f }, { .position = { 0.0f, 0.0f, -10.0f } });
	for (const float visibility : { 10.0f, 20.0f, 100.0f, 1e6f })
	{
		test.scene.fog = l3d::Fog{ .visibility = visibility, .thickness = infinite };

		SCOPED_TRACE(visibility);
		const Pixel pixel = test.Render().Middle();
		ExpectNear(pixel, test.RenderSky(white * (2.0f * std::pow(0.02f, 10.0f / visibility))), 1);
	}
}

TEST(Fog, AtTheEdgesOfTheImage_IsAsThickAsTheWayIsLong)
{
	constexpr float wall_distance = 10.0f;
	const l3d::Fog fog{ .visibility = 20.0f, .thickness = infinite };
	FogTest test{};
	test.AddSquareWith({ .base_color = {}, .emissive = white }, { .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * 20.0f });
	test.scene.fog = fog;

	const RenderedImage image = test.Render();

	constexpr float edge = 1.0f - 1.0f / RenderedImage::size;
	ExpectNear(image.At(edge, 0.0f), test.RenderSky(white * get_transmittance(fog, wall_distance * std::hypot(1.0f, edge))), 1);
	ExpectNear(image.At(edge, -edge), test.RenderSky(white * get_transmittance(fog, wall_distance * std::hypot(1.0f, edge, edge))), 1);
}

/* The image of a light through the fog, against adding up what is lost on each small part of the way */
TEST(Fog, AboveItsHeight_GetsThinner)
{
	constexpr float distance = 20.0f;
	const l3d::Fog fog{ .visibility = 25.0f, .height = 1000.0f, .thickness = 4.0f };
	FogTest test{};
	const l3d::InstanceHandle square = test.AddSquareWith({ .base_color = {}, .emissive = white, .double_sided = true }, {});
	for (const float camera_height : { -30.0f, -5.0f, 0.0f, 3.0f, 12.0f })
	{
		for (const float slope : { -0.9f, -0.3f, 0.0f, 0.0001f, 0.6f })
		{
			const lma::vec3 direction{ 0.0f, slope, -std::sqrt(1.0f - slope * slope) };
			test.scene.fog.reset();
			test.camera.position = { 0.0f, fog.height + camera_height, 0.0f };
			test.camera.LookAt(test.camera.position + direction);
			test.scene.SetTransform(square, l3d::Transform{ .position = test.camera.position + direction * distance, .scale = white * 3.0f }.ToMatrix());

			constexpr int step_count = 10000;
			double thick_distance = 0.0;
			for (int i = 0; i < step_count; i++)
			{
				const double height = camera_height + slope * distance * (i + 0.5) / step_count;
				thick_distance += std::exp(-std::max(height, 0.0) / fog.thickness) * distance / step_count;
			}

			test.scene.fog = fog;
			const Pixel pixel = test.Render().Middle();
			test.scene.fog.reset();

			SCOPED_TRACE(testing::Message() << "from " << camera_height << " with a slope of " << slope);
			ExpectNear(pixel, test.RenderSky(white * get_transmittance(fog, static_cast<float>(thick_distance))), 1);
		}
	}
}

TEST(Fog, UnderAUniformSky_HasItsColor)
{
	const lma::vec3 sky_color{ 0.2f, 0.4f, 0.6f };
	const lma::vec3 fog_color{ 1.0f, 0.5f, 0.25f };
	FogTest test{};
	test.AddSquareWith({ .base_color = {}, .emissive = white }, { .position = { 0.0f, 0.0f, -100.0f }, .scale = white * 50.0f });
	const Pixel sky_pixel = test.RenderSky(sky_color);
	const Pixel colored_pixel = test.RenderSky(sky_color * fog_color);
	test.scene.lighting.sky = l3d::Sky::Uniform(sky_color);

	test.scene.fog = l3d::Fog{ .visibility = 20.0f, .thickness = infinite };
	const RenderedImage image = test.Render();
	test.scene.fog->color = fog_color;
	const RenderedImage colored_image = test.Render();

	ExpectNear(image.Middle(), sky_pixel, 1);
	ExpectNear(image.At(0.9f, 0.9f), sky_pixel, 1);
	ExpectNear(colored_image.Middle(), colored_pixel, 1);
	ExpectNear(colored_image.At(0.9f, 0.9f), colored_pixel, 1);
}

TEST(Fog, OnTheGround_HidesTheHorizonButNotTheZenith)
{
	const l3d::Sky blue_above_red{ .zenith = { 0.0f, 0.0f, 0.5f }, .horizon = { 0.5f, 0.0f, 0.0f }, .ground = { 0.5f, 0.0f, 0.0f } };
	FogTest test{};
	const Pixel zenith = test.RenderSky(blue_above_red.zenith);
	test.scene.lighting.sky = blue_above_red;
	test.scene.fog = l3d::Fog{ .visibility = 1000.0f, .thickness = 2.0f, .color = {} };

	const Pixel horizon = test.Render().Middle();
	test.camera.rotation = lma::quat::RotationX(quarter_turn);
	const Pixel above = test.Render().Middle();

	EXPECT_EQ(horizon, (Pixel{ 0, 0, 0, 255 }));
	ExpectNear(above, zenith, 2);
}

/* The shares of the sunlight are those of the Henyey-Greenstein phase function, which add up to one over all directions */
TEST(Fog, WithTheSunBehindIt_Glows)
{
	const lma::vec3 illuminance{ 1.2f, 1.0f, 0.8f };
	FogTest test{};
	const Pixel towards_the_sun = test.RenderSky(illuminance * 0.4775f);
	const Pixel beside_the_sun = test.RenderSky(illuminance * 0.0427f);
	const Pixel away_from_the_sun = test.RenderSky(illuminance * 0.0177f);
	test.scene.fog = l3d::Fog{ .visibility = 100.0f, .thickness = infinite };

	const auto render_with_sun = [&](const lma::vec3& direction)
	{
		test.scene.lighting.sun = { .direction = direction, .illuminance = illuminance };
		return test.Render().Middle();
	};

	ExpectNear(render_with_sun({ 0.0f, 0.0f, 1.0f }), towards_the_sun, 1);
	ExpectNear(render_with_sun({ 0.0f, -1.0f, 0.0f }), beside_the_sun, 1);
	ExpectNear(render_with_sun({ 0.0f, 0.0f, -1.0f }), away_from_the_sun, 1);
}

TEST(Fog, InFrontOfSomethingTransparent_HidesItLikeSomethingOpaque)
{
	const lma::vec3 sky_color{ 0.1f, 0.2f, 0.3f };
	const lma::vec3 emissive{ 0.7f, 0.5f, 0.1f };
	const l3d::Fog fog{ .visibility = 20.0f, .thickness = infinite };
	for (const float distance : { 1.0f, 5.0f, 20.0f })
	{
		for (const float opacity : { 0.0f, 0.5f, 1.0f })
		{
			FogTest test{};
			const float transmittance = get_transmittance(fog, distance);
			const lma::vec3 surface_in_fog = emissive * transmittance + sky_color * (1.0f - transmittance);
			const Pixel expected = test.RenderSky(surface_in_fog * opacity + sky_color * (1.0f - opacity));
			test.scene.lighting.sky = l3d::Sky::Uniform(sky_color);
			test.scene.fog = fog;

			/* Black, and turned away from the sky that a rough surface reflects at a flat angle */
			test.AddSquareWith({ .base_color = {}, .metallic = 1.0f, .roughness = 1.0f, .emissive = emissive, .transparency = l3d::Transparency::Fade, .opacity = opacity }, { .position = { 0.0f, 0.0f, -distance } });

			SCOPED_TRACE(testing::Message() << "at " << distance << " with an opacity of " << opacity);
			ExpectNear(test.Render().Middle(), expected, 1);
		}
	}
}

/* The coverage of the glass is what it hides of the light behind it */
TEST(Fog, InFrontOfGlass_HidesWhatItReflectsAndWhatIsBehindIt)
{
	const l3d::Fog fog{ .visibility = 20.0f, .thickness = infinite };
	FogTest test{};
	const Pixel sky_pixel = test.RenderSky(white * 0.3f);
	test.scene.lighting.sky = l3d::Sky::Uniform(white * 0.3f);
	test.AddSquareWith({ .roughness = 0.0f, .transparency = l3d::Transparency::Glass, .opacity = 0.0f }, { .position = { 0.0f, 0.0f, -3.0f } });

	const Pixel without_fog = test.Render().Middle();
	test.scene.fog = fog;
	const Pixel with_fog = test.Render().Middle();

	ExpectNear(without_fog, sky_pixel, 1);
	ExpectNear(with_fog, sky_pixel, 1);
}

TEST(Fog, OverWater_IsOnlyAboveTheSurface)
{
	constexpr float camera_height = 4.0f;
	const l3d::Fog fog{ .visibility = 20.0f, .thickness = infinite };
	const auto render_ground = [&fog](const lma::vec3& emissive, bool has_fog)
	{
		FogTest test{};
		test.camera = { .position = { 0.0f, camera_height, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .vertical_field_of_view = lma::Angle::FromDegrees(10.0f) };
		test.AddSquareWith({ .base_color = {}, .emissive = emissive }, { .position = { 0.0f, -5.0f, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 5.0f });
		test.scene.water = l3d::Water{ .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = {}, .scattering = {} };
		if (has_fog)
		{
			test.scene.fog = fog;
		}
		return test.Render().Middle();
	};

	const Pixel in_fog = render_ground(white, true);

	ExpectNear(in_fog, render_ground(white * get_transmittance(fog, camera_height), false), 1);
	EXPECT_GT(in_fog.r, 50);
}

TEST(Fog, FarAwayOnWater_HidesTheHorizon)
{
	FogTest test{};
	test.camera.position = { 0.0f, 2.0f, 0.0f };
	test.scene.lighting = { .sun = no_sun, .sky = { .zenith = { 0.1f, 0.2f, 0.6f }, .horizon = { 0.5f, 0.3f, 0.3f }, .ground = {} } };
	test.scene.water = l3d::Water{ .absorption = white * 100.0f };
	test.scene.fog = l3d::Fog{ .visibility = 10.0f, .thickness = infinite };

	const RenderedImage image = test.Render();

	ExpectNear(image.At(0.0f, -0.04f), image.At(0.0f, 0.04f), 2);
	EXPECT_NE(image.At(0.0f, -0.9f), image.At(0.0f, 0.9f));
}

/* The way to the mirror is too short to see much fog on it */
TEST(Fog, InAMirror_HidesTheSkyButNotTheGround)
{
	constexpr float eighth_turn = 0.5f * quarter_turn;
	const l3d::Sky sky{ .zenith = { 0.6f, 0.1f, 0.1f }, .horizon = { 0.1f, 0.6f, 0.1f }, .ground = { 0.1f, 0.1f, 0.6f } };
	FogTest test{};
	const Pixel ground = test.RenderSky(sky.ground);
	const Pixel black = test.RenderSky({});
	const l3d::InstanceHandle mirror = test.AddSquareWith({ .metallic = 1.0f, .roughness = 0.0f }, {});
	test.scene.lighting.sky = sky;
	test.scene.fog = l3d::Fog{ .visibility = 2000.0f, .thickness = infinite, .color = {} };
	const auto render_with_angle = [&](float angle)
	{
		test.scene.SetTransform(mirror, l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationX(angle) }.ToMatrix());
		return test.Render().Middle();
	};

	ExpectNear(render_with_angle(0.0f), black, 1);
	ExpectNear(render_with_angle(-eighth_turn), black, 1);
	ExpectNear(render_with_angle(eighth_turn), ground, 3);
}

/* The light goes through all of the mist, on its way down to the mirror and again on its way up to the camera */
TEST(Fog, InAMirrorBelowTheCamera_IsFromTheHeightOfTheMirror)
{
	const l3d::Fog mist{ .visibility = 40.0f, .thickness = 12.0f, .color = {} };
	const float transmittance = get_transmittance(mist, mist.thickness);
	FogTest test{};
	const Pixel expected = test.RenderSky(white * (3.0f * transmittance * transmittance));
	test.camera = { .position = { 0.0f, 200.0f, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .vertical_field_of_view = lma::Angle::FromDegrees(1.0f) };
	test.AddSquareWith({ .metallic = 1.0f, .roughness = 0.0f }, { .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 10.0f });
	test.scene.lighting.sky = l3d::Sky::Uniform(white * 3.0f);
	test.scene.fog = mist;

	ExpectNear(test.Render().Middle(), expected, 1);
}

TEST(Fog, InTheReflectionOfWater_HidesTheSky)
{
	FogTest test{};
	test.camera.position = { 0.0f, 0.5f, 0.0f };
	test.scene.lighting.sky = l3d::Sky::Uniform(white);
	test.scene.water = l3d::Water{ .wind_speed = 0.0f, .wave_height = 0.0f, .absorption = white * 100.0f, .scattering = {} };
	const Pixel without_fog = test.Render().At(0.0f, -0.1f);
	test.scene.fog = l3d::Fog{ .visibility = 2000.0f, .thickness = infinite, .color = {} };

	EXPECT_GT(without_fog.r, 100);
	ExpectNear(test.Render().At(0.0f, -0.1f), { 0, 0, 0, 255 }, 2);
}

TEST(FogDeathTest, Render_WithoutVisibilityOrThickness_StopsTheProgram)
{
	SceneTest test{};
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);

	for (const l3d::Fog& fog : { l3d::Fog{ .visibility = 0.0f }, l3d::Fog{ .thickness = 0.0f } })
	{
		test.scene.fog = fog;
		EXPECT_DEATH(test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView()), "The visibility and thickness of fog have to be more than 0");
	}
}

#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace
{
	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Material mirror{ .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Material rough_metal{ .metallic = 1.0f, .roughness = 0.6f };
	const l3d::Material matte{ .roughness = 1.0f };

	const lma::vec3 red{ 0.7f, 0.05f, 0.05f };
	const lma::vec3 green{ 0.05f, 0.7f, 0.05f };
	const lma::vec3 blue{ 0.05f, 0.05f, 0.7f };

	using ColorOfDirection = std::function<lma::vec3(const lma::vec3& direction)>;

	lgx::HdrImage PaintPanorama(u32 width, u32 height, const ColorOfDirection& get_color)
	{
		constexpr float pi = static_cast<float>(lma::pi);
		lgx::HdrImage panorama(width, height);
		for (u32 y = 0; y < height; y++)
		{
			for (u32 x = 0; x < width; x++)
			{
				const float turn = 2.0f * pi * ((x + 0.5f) / width - 0.5f);
				const float angle_from_top = pi * (y + 0.5f) / height;
				const lma::vec3 direction{ std::sin(angle_from_top) * std::sin(turn), std::cos(angle_from_top), -std::sin(angle_from_top) * std::cos(turn) };
				const lma::vec3 color = get_color(direction);

				const u32 texel = 4 * (y * width + x);
				panorama.SetData(texel, color.x());
				panorama.SetData(texel + 1, color.y());
				panorama.SetData(texel + 2, color.z());
			}
		}
		return panorama;
	}

	lgx::HdrImage PaintPanorama(const lma::vec3& color)
	{
		return PaintPanorama(16, 8, [&color](const lma::vec3&) { return color; });
	}

	/* Green in front of a camera that is not rotated, red to the right of it and blue elsewhere */
	lma::vec3 GetColorOfSide(const lma::vec3& direction)
	{
		constexpr float edge = 0.7f;
		if (direction.z() < -edge)
		{
			return green;
		}
		return direction.x() > edge ? red : blue;
	}

	l3d::Lighting CreateLighting(SceneTest& test, lgx::HdrImage panorama)
	{
		return { .sun = no_sun, .sky = { .environment = test.scene.AddEnvironment(std::move(panorama)) } };
	}

	Pixel RenderTowards(SceneTest& test, const lma::vec3& target)
	{
		test.camera.LookAt(target);
		return test.Render().Middle();
	}

	/* The square covers the middle of the view, and leaves room for the background around it */
	l3d::InstanceHandle AddSquareInFront(SceneTest& test, l3d::MaterialHandle material, const lma::quat& rotation = {})
	{
		const l3d::Transform transform{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = rotation };
		return test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = transform.ToMatrix() });
	}

	l3d::InstanceHandle AddSquareInFront(SceneTest& test, const l3d::Material& material, const lma::quat& rotation = {})
	{
		return AddSquareInFront(test, test.scene.AddMaterial(material), rotation);
	}
}

TEST(Environment, WithOneColor_LooksLikeAUniformSky)
{
	const lma::vec3 color{ 0.5f, 0.3f, 0.1f };
	SceneTest test{};
	const l3d::MaterialHandle square_material = test.scene.AddMaterial({});
	AddSquareInFront(test, square_material);
	const l3d::Lighting environment_lighting = CreateLighting(test, PaintPanorama(color));
	for (const l3d::Material& material : { mirror, rough_metal, matte })
	{
		test.scene.SetMaterial(square_material, material);
		test.scene.lighting = environment_lighting;
		const RenderedImage with_environment = test.Render();
		test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(color) };
		const RenderedImage with_sky = test.Render();

		SCOPED_TRACE(testing::Message() << "roughness " << material.roughness);
		ExpectNear(with_environment.Middle(), with_sky.Middle(), 1);
		ExpectNear(with_environment.At(-0.9f, 0.9f), with_sky.At(-0.9f, 0.9f), 1);
	}
}

/* This covers every step from the image to the light on the surfaces, since the light from the sky has tests of its own */
TEST(Environment, WithAPaintingOfTheSky_LooksLikeTheSky)
{
	const l3d::Sky sky{ .zenith = red, .horizon = green, .ground = blue };
	const auto get_color_of_sky = [&sky](const lma::vec3& direction)
	{
		/* As in Sky.hlsli */
		const float zenith_share = 1.0f - std::pow(1.0f - std::max(direction.y(), 0.0f), 3.0f);
		const float haze = std::clamp(-direction.y() / 0.1f, 0.0f, 1.0f);
		const float ground_share = haze * haze * (3.0f - 2.0f * haze);
		return sky.horizon + (sky.zenith - sky.horizon) * zenith_share + (sky.ground - sky.horizon) * ground_share;
	};

	SceneTest test{};
	const l3d::MeshHandle mesh = AddSquare(test.scene);
	const l3d::MaterialHandle material = test.scene.AddMaterial(mirror);
	std::vector<lma::vec2> screen_positions{};
	for (int row = -2; row <= 2; row++)
	{
		for (int column = -2; column <= 2; column++)
		{
			/* None of them faces the horizon exactly, whose color is between two rows of the painting */
			const lma::quat rotation = lma::quat::RotationX(0.45f * row + 0.1f) * lma::quat::RotationY(-0.45f * column);
			const lma::vec2 screen_position{ 0.38f * column, 0.38f * row };
			const l3d::Transform transform{ .position = { screen_position.x(), screen_position.y(), -1.0f }, .rotation = rotation, .scale = { 0.12f, 0.12f, 0.12f } };
			test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = transform.ToMatrix() });
			screen_positions.push_back(screen_position);
		}
	}
	const l3d::EnvironmentHandle painting = test.scene.AddEnvironment(PaintPanorama(512, 256, get_color_of_sky));

	for (const float roughness : { 0.0f, 0.1f, 0.3f, 0.6f, 1.0f })
	{
		for (const float metallic : { 0.0f, 1.0f })
		{
			test.scene.SetMaterial(material, { .metallic = metallic, .roughness = roughness });
			test.scene.lighting = { .sun = no_sun, .sky = sky };
			const RenderedImage with_sky = test.Render();
			test.scene.lighting.sky.environment = painting;
			const RenderedImage with_environment = test.Render();

			/* Both only have the light for some roughnesses, and blend it for those between them */
			constexpr int tolerance = 6;
			SCOPED_TRACE(testing::Message() << "roughness " << roughness << " metallic " << metallic);
			for (const lma::vec2& position : screen_positions)
			{
				SCOPED_TRACE(testing::Message() << "at " << position.x() << ", " << position.y());
				ExpectNear(with_environment.At(position.x(), position.y()), with_sky.At(position.x(), position.y()), tolerance);
			}
		}
	}
}

TEST(Environment, BehindTheObjects_HasItsMiddleInFrontOfTheCamera)
{
	SceneTest test{};
	test.scene.lighting = CreateLighting(test, PaintPanorama(64, 32, GetColorOfSide));

	ExpectNear(test.Render().Middle(), test.RenderSky(green), 1);
	ExpectNear(RenderTowards(test, { 1.0f, 0.0f, 0.0f }), test.RenderSky(red), 1);
	ExpectNear(RenderTowards(test, { -1.0f, 0.0f, 0.0f }), test.RenderSky(blue), 1);
	ExpectNear(RenderTowards(test, { 0.0f, 0.0f, 1.0f }), test.RenderSky(blue), 1);
}

TEST(Environment, AboveTheCamera_IsTheTopOfTheImage)
{
	SceneTest test{};
	test.scene.lighting = CreateLighting(test, PaintPanorama(64, 32, [](const lma::vec3& direction) { return direction.y() > 0.0f ? red : blue; }));

	ExpectNear(RenderTowards(test, { 0.0f, 1.0f, 0.0f }), test.RenderSky(red), 1);
	ExpectNear(RenderTowards(test, { 0.0f, -1.0f, 0.0f }), test.RenderSky(blue), 1);
}

TEST(Environment, Turned_GoesCounterclockwiseFromAbove)
{
	SceneTest test{};
	test.scene.lighting = CreateLighting(test, PaintPanorama(64, 32, GetColorOfSide));

	test.scene.lighting.sky.environment_turn = lma::Angle::FromDegrees(90.0f);

	ExpectNear(RenderTowards(test, { -1.0f, 0.0f, 0.0f }), test.RenderSky(green), 1);
	ExpectNear(RenderTowards(test, { 0.0f, 0.0f, -1.0f }), test.RenderSky(red), 1);
}

TEST(Environment, InAMirror_IsWhatIsInTheReflectedDirection)
{
	constexpr float eighth_turn = static_cast<float>(lma::pi / 4.0);
	SceneTest test{};
	AddSquareInFront(test, mirror, lma::quat::RotationY(eighth_turn));
	test.scene.lighting = CreateLighting(test, PaintPanorama(64, 32, GetColorOfSide));

	ExpectNear(test.Render().Middle(), test.RenderSky(red), 3);

	test.scene.lighting.sky.environment_turn = lma::Angle::FromDegrees(-90.0f);
	ExpectNear(test.Render().Middle(), test.RenderSky(green), 3);
}

TEST(Environment, Brightness_ChangesTheBackgroundAndTheLight)
{
	SceneTest test{};
	const l3d::MaterialHandle square_material = test.scene.AddMaterial({});
	AddSquareInFront(test, square_material);
	l3d::Lighting brighter_lighting = CreateLighting(test, PaintPanorama({ 0.2f, 0.2f, 0.2f }));
	brighter_lighting.sky.environment_brightness = 3.0f;
	const l3d::Lighting bright_lighting = CreateLighting(test, PaintPanorama({ 0.6f, 0.6f, 0.6f }));
	for (const l3d::Material& material : { mirror, matte })
	{
		test.scene.SetMaterial(square_material, material);
		test.scene.lighting = brighter_lighting;
		const RenderedImage brighter = test.Render();
		test.scene.lighting = bright_lighting;
		const RenderedImage bright = test.Render();

		SCOPED_TRACE(testing::Message() << "roughness " << material.roughness);
		ExpectNear(brighter.Middle(), bright.Middle(), 1);
		ExpectNear(brighter.At(-0.9f, 0.9f), bright.At(-0.9f, 0.9f), 1);
	}
}

/* A lamp that is this small only gives light if it is much brighter than white */
TEST(Environment, WithASmallAndBrightLight_LightsTheSideThatFacesIt)
{
	const auto get_color = [](const lma::vec3& direction)
	{
		const bool is_lamp = direction.x() > 0.99f;
		return is_lamp ? lma::vec3{ 60.0f, 60.0f, 60.0f } : lma::vec3{};
	};
	constexpr float turn_to_side = 1.2f;
	SceneTest test{};
	const l3d::InstanceHandle square = AddSquareInFront(test, matte, lma::quat::RotationY(turn_to_side));
	test.scene.lighting = CreateLighting(test, PaintPanorama(128, 64, get_color));

	/* The lamp takes up a hundredth of what the surface sees, and is nearly straight above it */
	const Pixel lit = test.Render().Middle();
	test.scene.RemoveInstance(square);
	AddSquareInFront(test, matte, lma::quat::RotationY(-turn_to_side));
	const Pixel facing_away = test.Render().Middle();
	EXPECT_GT(lit.r, test.RenderSky({ 0.7f, 0.7f, 0.7f }).r);
	ExpectNear(facing_away, {}, 5);
}

/* The sun is behind the camera and as large as the real one. Its reflection should be the same at each of these places around
   the middle. */
TEST(Environment, WithASunInIt_LeavesNoSpotsInRoughMetal)
{
	constexpr float turn = 0.6f;
	const lma::vec3 to_sun{ -std::sin(turn), 0.0f, std::cos(turn) };
	const auto get_color = [&to_sun](const lma::vec3& direction)
	{
		const float cosine_of_radius = std::cos(lma::Angle::DegreesToRadians(0.54f));
		const bool is_sun = lma::vec3::Dot(direction, to_sun) > cosine_of_radius;
		return is_sun ? lma::vec3{ 2500.0f, 2500.0f, 2500.0f } : lma::vec3{};
	};
	SceneTest test{};
	const l3d::MaterialHandle material = test.scene.AddMaterial(rough_metal);
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	test.scene.lighting = CreateLighting(test, PaintPanorama(512, 256, get_color));
	test.scene.lighting.sky.environment_turn = lma::Angle::FromRadians(turn);

	for (const float roughness : { 0.35f, 0.5f, 0.7f })
	{
		test.scene.SetMaterial(material, { .metallic = 1.0f, .roughness = roughness });

		const RenderedImage image = test.Render();

		SCOPED_TRACE(testing::Message() << "roughness " << roughness);
		EXPECT_GT(image.Middle().r, 50);
		for (const float distance : { 0.1f, 0.2f, 0.3f })
		{
			const float nearer = 0.4f * distance;
			std::vector<int> brightnesses{};
			for (const float x_sign : { -1.0f, 1.0f })
			{
				for (const float y_sign : { -1.0f, 1.0f })
				{
					brightnesses.push_back(image.At(x_sign * distance, y_sign * nearer).r);
					brightnesses.push_back(image.At(x_sign * nearer, y_sign * distance).r);
				}
			}
			const auto [darkest, brightest] = std::ranges::minmax(brightnesses);
			EXPECT_LE(brightest - darkest, 8) << "from " << darkest << " to " << brightest << " at the distance " << distance;
		}
	}
}

TEST(Environment, WithTexelsThatAreNotColors_StillLightsTheScene)
{
	constexpr float infinity = std::numeric_limits<float>::infinity();
	constexpr float not_a_number = std::numeric_limits<float>::quiet_NaN();
	SceneTest test{};
	AddSquareInFront(test, matte);
	lgx::HdrImage panorama = PaintPanorama(green);
	panorama.SetData(0, -infinity);
	panorama.SetData(4, not_a_number);
	panorama.SetData(8, -1.0f);
	test.scene.lighting = CreateLighting(test, std::move(panorama));

	const RenderedImage image = test.Render();

	ExpectNear(image.Middle(), test.RenderSky(green), 3);
	ExpectNear(image.At(-0.9f, 0.0f), test.RenderSky(green), 1);
}

TEST(Environment, TooBrightToStore_IsWhite)
{
	const lma::vec3 too_bright{ 300000.0f, 300000.0f, 300000.0f };
	for (const l3d::Antialiasing antialiasing : { l3d::Antialiasing::None, l3d::Antialiasing::Temporal })
	{
		SceneTest test{};
		test.renderer.SetAntialiasing(test.ctx, antialiasing);
		AddSquareInFront(test, mirror);
		test.scene.lighting = CreateLighting(test, PaintPanorama(too_bright));
		test.scene.lighting.sky.environment_brightness = 10.0f;

		const RenderedImage image = test.Render();

		ExpectNear(image.Middle(), { 255, 255, 255 }, 1);
		ExpectNear(image.At(-0.9f, 0.9f), { 255, 255, 255 }, 1);
	}
}

TEST(Environment, OfTheSky_CanChangeWithoutAnUpload)
{
	SceneTest test{};
	const l3d::EnvironmentHandle red_environment = test.scene.AddEnvironment(PaintPanorama(red));
	const l3d::EnvironmentHandle blue_environment = test.scene.AddEnvironment(PaintPanorama(blue));

	test.scene.lighting = { .sun = no_sun, .sky = { .environment = red_environment } };
	ExpectNear(test.Render().Middle(), test.RenderSky(red), 1);

	test.scene.lighting.sky.environment = blue_environment;
	ExpectNear(test.Render().Middle(), test.RenderSky(blue), 1);
}

TEST(Environment, RemoveEnvironment_LeavesTheOthers)
{
	SceneTest test{};
	const l3d::EnvironmentHandle removed = test.scene.AddEnvironment(PaintPanorama(red));
	const l3d::EnvironmentHandle kept = test.scene.AddEnvironment(PaintPanorama(blue));
	const l3d::EnvironmentHandle removed_before_the_upload = test.scene.AddEnvironment(PaintPanorama(red));
	test.scene.lighting = { .sun = no_sun, .sky = { .environment = kept } };

	test.scene.RemoveEnvironment(removed_before_the_upload);
	test.Render();
	test.scene.RemoveEnvironment(removed);

	EXPECT_FALSE(test.scene.Contains(removed));
	EXPECT_FALSE(test.scene.Contains(removed_before_the_upload));
	EXPECT_TRUE(test.scene.Contains(kept));
	ExpectNear(test.Render().Middle(), test.RenderSky(blue), 1);
}

TEST(EnvironmentDeathTest, Render_WithARemovedEnvironment_StopsTheProgram)
{
	SceneTest test{};
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.lighting = CreateLighting(test, PaintPanorama(red));
	test.scene.RemoveEnvironment(test.scene.lighting.sky.environment);
	test.scene.UploadChanges(test.ctx, cmd_buf);

	EXPECT_DEATH(test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView()), "The environment is not in the scene");
}

TEST(EnvironmentDeathTest, Render_WithAnEnvironmentThatWasNotUploaded_StopsTheProgram)
{
	SceneTest test{};
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.scene.lighting = CreateLighting(test, PaintPanorama(red));

	EXPECT_DEATH(test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView()), "needs UploadChanges");
}

TEST(EnvironmentDeathTest, AddEnvironment_WithAnEmptyPanorama_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.AddEnvironment(lgx::HdrImage{}), "The panorama of an environment is empty");
}

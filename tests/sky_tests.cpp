#include <gtest/gtest.h>
#include "SceneRendering.h"

namespace
{
	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Sky red_green_and_blue{ .zenith = { 0.6f, 0.1f, 0.1f }, .horizon = { 0.1f, 0.6f, 0.1f }, .ground = { 0.1f, 0.1f, 0.6f } };

	/* A white square in the middle of the view */
	struct TurnedSquareTest : SceneTest
	{
		TurnedSquareTest() { scene.lighting = { .sun = no_sun, .sky = red_green_and_blue }; }

		/* The angle is around the x axis */
		Pixel RenderSquare(const l3d::Material& square_material, float angle)
		{
			scene.SetMaterial(material, square_material);
			scene.SetTransform(square, l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationX(angle) }.ToMatrix());
			return Render().Middle();
		}

		l3d::MaterialHandle material{ scene.AddMaterial({}) };
		l3d::InstanceHandle square{ scene.AddInstance({ .mesh = AddSquare(scene), .material = material }) };
	};

	const l3d::Material mirror{ .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Material matte{ .roughness = 1.0f };
	constexpr float eighth_turn = static_cast<float>(lma::pi / 4.0);
}

TEST(Sky, BehindTheObjects_HasTheColorOfTheDirection)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = red_green_and_blue };
	const auto render_towards = [&test](const lma::vec3& target)
	{
		test.camera.LookAt(target);
		return test.Render().Middle();
	};

	ExpectNear(render_towards({ 0.0f, 1.0f, 0.0f }), test.RenderSky(red_green_and_blue.zenith), 1);
	ExpectNear(render_towards({ 1.0f, 0.0f, 1.0f }), test.RenderSky(red_green_and_blue.horizon), 1);
	ExpectNear(render_towards({ 0.0f, -1.0f, 0.0f }), test.RenderSky(red_green_and_blue.ground), 1);
}

TEST(Sky, InAMirror_HasTheColorOfTheReflectedDirection)
{
	constexpr int tolerance = 3;
	TurnedSquareTest test{};
	ExpectNear(test.RenderSquare(mirror, -eighth_turn), test.RenderSky(red_green_and_blue.zenith), tolerance);
	ExpectNear(test.RenderSquare(mirror, 0.0f), test.RenderSky(red_green_and_blue.horizon), tolerance);
	ExpectNear(test.RenderSquare(mirror, eighth_turn), test.RenderSky(red_green_and_blue.ground), tolerance);
}

/* The middle of the reflection is at the horizon, so it only gets light from the ground when it is blurred */
TEST(Sky, InAMetal_IsBlurrierTheRougherItIs)
{
	const l3d::Sky bright_ground{ .zenith = {}, .horizon = {}, .ground = { 1.0f, 1.0f, 1.0f } };
	TurnedSquareTest test{};
	test.scene.lighting.sky = bright_ground;
	const auto render_metal = [&test](float roughness) { return test.RenderSquare({ .metallic = 1.0f, .roughness = roughness }, 0.0f); };

	EXPECT_LT(render_metal(0.0f).r, test.RenderSky({ 0.05f, 0.05f, 0.05f }).r);
	EXPECT_GT(render_metal(0.3f).r, test.RenderSky({ 0.1f, 0.1f, 0.1f }).r);
	EXPECT_GT(render_metal(0.6f).r, test.RenderSky({ 0.3f, 0.3f, 0.3f }).r);
}

TEST(Sky, OnMatteSurfaces_LightsThemFromTheSideTheyFace)
{
	TurnedSquareTest test{};
	const Pixel facing_up = test.RenderSquare(matte, -1.5f * eighth_turn);
	const Pixel facing_down = test.RenderSquare(matte, 1.5f * eighth_turn);

	EXPECT_GT(facing_up.r, facing_up.b);
	EXPECT_GT(facing_down.b, facing_down.r);
}

/* Half of the light on a wall comes from below the horizon, which is all from the ground except for a little haze */
TEST(Sky, OnAMatteWall_IsHalfFromTheGround)
{
	TurnedSquareTest test{};
	test.scene.lighting.sky = { .zenith = {}, .horizon = {}, .ground = { 1.0f, 1.0f, 1.0f } };

	const Pixel pixel = test.RenderSquare(matte, 0.0f);

	EXPECT_GT(pixel.r, test.RenderSky({ 0.43f, 0.43f, 0.43f }).r);
	EXPECT_LT(pixel.r, test.RenderSky({ 0.5f, 0.5f, 0.5f }).r);
}

#include <gtest/gtest.h>
#include "SceneRendering.h"

namespace
{
	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Sky red_green_and_blue{ .zenith = { 0.6f, 0.1f, 0.1f }, .horizon = { 0.1f, 0.6f, 0.1f }, .ground = { 0.1f, 0.1f, 0.6f } };

	/* The middle of an image that has nothing but a sky with this color */
	Pixel GetPixelOf(const lma::vec3& color)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(color) };
		return test.Render().Middle();
	}

	/* A white square in the middle of the view, which is turned around the x axis */
	Pixel RenderTurnedSquare(const l3d::Material& material, float angle)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = no_sun, .sky = red_green_and_blue };
		const l3d::Transform transform{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationX(angle) };
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial(material), .transform = transform.ToMatrix() });
		return test.Render().Middle();
	}

	const l3d::Material mirror{ .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Material matte{ .roughness = 1.0f };
	constexpr float eighth_turn = static_cast<float>(lma::pi / 4.0);
}

TEST(Sky, BehindTheObjects_HasTheColorOfTheDirection)
{
	const auto render_towards = [](const lma::vec3& target)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = no_sun, .sky = red_green_and_blue };
		test.camera.LookAt(target);
		return test.Render().Middle();
	};

	ExpectNear(render_towards({ 0.0f, 1.0f, 0.0f }), GetPixelOf(red_green_and_blue.zenith), 1);
	ExpectNear(render_towards({ 1.0f, 0.0f, 1.0f }), GetPixelOf(red_green_and_blue.horizon), 1);
	ExpectNear(render_towards({ 0.0f, -1.0f, 0.0f }), GetPixelOf(red_green_and_blue.ground), 1);
}

TEST(Sky, InAMirror_HasTheColorOfTheReflectedDirection)
{
	constexpr int tolerance = 3;
	ExpectNear(RenderTurnedSquare(mirror, -eighth_turn), GetPixelOf(red_green_and_blue.zenith), tolerance);
	ExpectNear(RenderTurnedSquare(mirror, 0.0f), GetPixelOf(red_green_and_blue.horizon), tolerance);
	ExpectNear(RenderTurnedSquare(mirror, eighth_turn), GetPixelOf(red_green_and_blue.ground), tolerance);
}

/* The middle of the reflection is at the horizon, so it only gets light from the ground when it is blurred */
TEST(Sky, InAMetal_IsBlurrierTheRougherItIs)
{
	const l3d::Sky bright_ground{ .zenith = {}, .horizon = {}, .ground = { 1.0f, 1.0f, 1.0f } };
	const auto render_metal = [&](float roughness)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = no_sun, .sky = bright_ground };
		const l3d::MaterialHandle metal = test.scene.AddMaterial({ .metallic = 1.0f, .roughness = roughness });
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = metal, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
		return test.Render().Middle();
	};

	EXPECT_LT(render_metal(0.0f).r, GetPixelOf({ 0.05f, 0.05f, 0.05f }).r);
	EXPECT_GT(render_metal(0.3f).r, GetPixelOf({ 0.1f, 0.1f, 0.1f }).r);
	EXPECT_GT(render_metal(0.6f).r, GetPixelOf({ 0.3f, 0.3f, 0.3f }).r);
}

TEST(Sky, OnMatteSurfaces_LightsThemFromTheSideTheyFace)
{
	const Pixel facing_up = RenderTurnedSquare(matte, -1.5f * eighth_turn);
	const Pixel facing_down = RenderTurnedSquare(matte, 1.5f * eighth_turn);

	EXPECT_GT(facing_up.r, facing_up.b);
	EXPECT_GT(facing_down.b, facing_down.r);
}

/* Half of the light on a wall comes from below the horizon, which is all from the ground except for a little haze */
TEST(Sky, OnAMatteWall_IsHalfFromTheGround)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = { .zenith = {}, .horizon = {}, .ground = { 1.0f, 1.0f, 1.0f } } };
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial(matte), .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });

	const Pixel pixel = test.Render().Middle();

	EXPECT_GT(pixel.r, GetPixelOf({ 0.43f, 0.43f, 0.43f }).r);
	EXPECT_LT(pixel.r, GetPixelOf({ 0.5f, 0.5f, 0.5f }).r);
}

#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <lutra-3d/internal/View.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	constexpr float quarter_turn = 0.5f * static_cast<float>(lma::pi);
	constexpr float wall_distance = 4.0f;
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };

	enum class LampKind
	{
		Point,
		NarrowSpot,
		WideSpot,
	};

	struct Lamp
	{
		LampKind kind{ LampKind::Point };
		lma::vec3 position{ 0.0f, 2.0f, 0.0f };

		/* The spot lights point there */
		lma::vec3 target{ 0.0f, 0.0f, -wall_distance };
		bool casts_shadows{ true };
		float shadow_start{ 0.05f };
	};

	l3d::SpotLight get_spot_light(const Lamp& lamp)
	{
		const float outer_angle = lamp.kind == LampKind::NarrowSpot ? 50.0f : 80.0f;
		return {
			.position = lamp.position,
			.direction = lamp.target - lamp.position,
			.intensity = white * 20.0f,
			.range = 20.0f,
			.inner_angle = lma::Angle::FromDegrees(outer_angle - 5.0f),
			.outer_angle = lma::Angle::FromDegrees(outer_angle),
			.casts_shadows = lamp.casts_shadows,
			.shadow_start = lamp.shadow_start,
		};
	}

	l3d::PointLight get_point_light(const Lamp& lamp)
	{
		return { .position = lamp.position, .intensity = white * 20.0f, .range = 20.0f, .casts_shadows = lamp.casts_shadows, .shadow_start = lamp.shadow_start };
	}

	l3d::LightHandle add_lamp(l3d::Scene& scene, const Lamp& lamp)
	{
		return lamp.kind == LampKind::Point ? scene.AddLight(get_point_light(lamp)) : scene.AddLight(get_spot_light(lamp));
	}

	void set_lamp(l3d::Scene& scene, l3d::LightHandle light, const Lamp& lamp)
	{
		if (lamp.kind == LampKind::Point)
		{
			scene.SetLight(light, get_point_light(lamp));
			return;
		}
		scene.SetLight(light, get_spot_light(lamp));
	}

	struct DarkTest : SceneTest
	{
		DarkTest() { scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) }; }

		l3d::InstanceHandle AddSquareWith(const l3d::Material& material, const l3d::Transform& transform)
		{
			return scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}
	};

	/* A wall that fills the view */
	struct DarkWallTest : DarkTest
	{
		explicit DarkWallTest(const l3d::Material& wall_material = { .roughness = 1.0f })
		{
			AddSquareWith(wall_material, { .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * (2.0f * wall_distance) });
		}
	};

	/* Between the usual lamp and the middle of the wall, and above what the camera sees */
	const l3d::Transform in_front_of_the_lamp{ .position = { 0.0f, 1.5f, -1.0f }, .scale = white * 0.2f };

	lma::vec3 rotate(const lma::quat& rotation, const lma::vec3& v)
	{
		const lma::mat4 matrix = rotation.ToMat4();
		const auto get_row = [&matrix](int row) { return lma::vec3(matrix[4 * row], matrix[4 * row + 1], matrix[4 * row + 2]); };
		return { lma::vec3::Dot(get_row(0), v), lma::vec3::Dot(get_row(1), v), lma::vec3::Dot(get_row(2), v) };
	}
}

static std::string get_kind_name(const testing::TestParamInfo<LampKind>& test)
{
	switch (test.param)
	{
	case LampKind::Point:
		return "Point";
	case LampKind::NarrowSpot:
		return "NarrowSpot";
	default:
		return "WideSpot";
	}
}

class LampWithShadows : public testing::TestWithParam<LampKind>
{
};

INSTANTIATE_TEST_SUITE_P(LocalShadow, LampWithShadows, testing::Values(LampKind::Point, LampKind::NarrowSpot, LampKind::WideSpot), get_kind_name);

/* Everything is turned together, so the image is always the same while the lamp shines in other directions */
TEST_P(LampWithShadows, InEveryDirection_ShadesExactlyWhatIsBehindTheCaster)
{
	const Lamp lamp{ .kind = GetParam(), .position = { 0.3f, 2.0f, 0.5f } };
	const l3d::Transform caster{ .position = { 0.2f, 1.3f, -1.0f }, .scale = white * 0.45f };
	const l3d::Transform wall{ .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * (2.0f * wall_distance) };
	DarkTest test{};
	const l3d::InstanceHandle caster_instance = test.AddSquareWith({}, caster);
	const l3d::InstanceHandle wall_instance = test.AddSquareWith({ .roughness = 1.0f }, wall);
	const l3d::LightHandle light = add_lamp(test.scene, lamp);

	for (int turn = 0; turn < 12; turn++)
	{
		const lma::quat around_x = lma::quat::RotationX(0.5f * quarter_turn * static_cast<float>(turn % 8));
		const lma::quat rotation = turn < 8 ? around_x : lma::quat::RotationY(0.5f * quarter_turn * static_cast<float>(2 * turn - 15));
		const auto turn_square = [&rotation](const l3d::Transform& square) { return l3d::Transform{ .position = rotate(rotation, square.position), .rotation = rotation, .scale = square.scale }.ToMatrix(); };
		Lamp turned_lamp{ .kind = lamp.kind, .position = rotate(rotation, lamp.position), .target = rotate(rotation, lamp.target) };
		test.camera.rotation = rotation;
		test.scene.SetTransform(wall_instance, turn_square(wall));
		test.scene.SetTransform(caster_instance, turn_square(caster));

		set_lamp(test.scene, light, turned_lamp);
		const RenderedImage image = test.Render();
		turned_lamp.casts_shadows = false;
		set_lamp(test.scene, light, turned_lamp);
		const RenderedImage image_without_shadows = test.Render();

		SCOPED_TRACE(turn);
		u32 shaded_count = 0;
		for (u32 i = 0; i < image.pixels.size(); i++)
		{
			const float x = (static_cast<float>(i % RenderedImage::size) + 0.5f) / RenderedImage::size * 2.0f - 1.0f;
			const float y = 1.0f - (static_cast<float>(i / RenderedImage::size) + 0.5f) / RenderedImage::size * 2.0f;

			/* How far from the middle of the caster something at its depth is, where its edge is at 1 */
			const auto get_distance = [&caster](float at_x, float at_y)
			{
				return std::max(std::abs(at_x - caster.position.x()), std::abs(at_y - caster.position.y())) / caster.scale.x();
			};
			constexpr float blur = 0.08f;
			const bool is_wall = get_distance(-caster.position.z() * x, -caster.position.z() * y) > 1.0f + blur;
			const float share_of_way = (caster.position.z() - lamp.position.z()) / (-wall_distance - lamp.position.z());
			const float distance = get_distance(std::lerp(lamp.position.x(), wall_distance * x, share_of_way), std::lerp(lamp.position.y(), wall_distance * y, share_of_way));
			if (!is_wall || std::abs(distance - 1.0f) < blur)
			{
				continue;
			}

			shaded_count += distance < 1.0f ? 1 : 0;
			ExpectNear(image.pixels[i], distance < 1.0f ? black : image_without_shadows.pixels[i], 1);
		}
		EXPECT_GT(shaded_count, 100u);
		EXPECT_NE(image_without_shadows.At(0.0f, -0.3f), black);
	}
}

TEST_P(LampWithShadows, InAnEmptyRoom_LeavesNoShadowsOnTheWalls)
{
	constexpr float half_size = 4.0f;
	DarkTest test{};
	const std::array<lma::quat, 6> sides = {
		lma::quat::RotationY(0.0f), lma::quat::RotationY(quarter_turn), lma::quat::RotationY(2.0f * quarter_turn), lma::quat::RotationY(3.0f * quarter_turn), lma::quat::RotationX(quarter_turn), lma::quat::RotationX(-quarter_turn)
	};
	for (const lma::quat& side : sides)
	{
		test.AddSquareWith({ .roughness = 1.0f }, { .position = rotate(side, { 0.0f, 0.0f, -half_size }), .rotation = side, .scale = white * half_size });
	}
	const l3d::LightHandle light = add_lamp(test.scene, {});

	for (const lma::vec3& position : { lma::vec3(0.0f, 0.0f, 0.0f), lma::vec3(1.0f, -3.5f, -2.0f), lma::vec3(-3.8f, 2.0f, 3.0f) })
	{
		Lamp lamp{ .kind = GetParam(), .position = position, .target = { 0.5f, 1.0f, -half_size } };
		for (const lma::quat& side : sides)
		{
			test.camera.rotation = side;
			lamp.casts_shadows = true;
			set_lamp(test.scene, light, lamp);
			const RenderedImage image = test.Render();
			lamp.casts_shadows = false;
			set_lamp(test.scene, light, lamp);
			const RenderedImage image_without_shadows = test.Render();

			/* The pixels at the edges show the corners of the room, where the blur reaches the next wall */
			for (u32 row = 1; row < RenderedImage::size - 1; row++)
			{
				for (u32 column = 1; column < RenderedImage::size - 1; column++)
				{
					const u32 i = row * RenderedImage::size + column;
					ExpectNear(image.pixels[i], image_without_shadows.pixels[i], 1);
				}
			}
		}
	}
}

TEST_P(LampWithShadows, ThingsThatAreNotInFrontOfIt_CastNoShadows)
{
	DarkWallTest test{};
	const Lamp lamp{ .kind = GetParam(), .shadow_start = 0.5f };
	add_lamp(test.scene, lamp);
	const Pixel without_caster = test.Render().Middle();
	const l3d::InstanceHandle caster = test.AddSquareWith({}, {});

	EXPECT_NE(without_caster, black);
	const auto get_position = [&lamp](float distance) { return lamp.position + (lamp.target - lamp.position).GetNormalized() * distance; };
	for (const float distance : { -1.0f, 0.3f, 6.0f })
	{
		/* Large enough to be further away than the start of the shadows at its edges */
		test.scene.SetTransform(caster, l3d::Transform{ .position = get_position(distance), .scale = white * 0.6f }.ToMatrix());

		SCOPED_TRACE(distance);
		ExpectNear(test.Render().Middle(), without_caster, 1);
	}

	test.scene.SetTransform(caster, l3d::Transform{ .position = get_position(0.7f), .scale = white * 0.1f }.ToMatrix());
	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(LocalShadow, WithoutCastsShadows_IsNotThere)
{
	DarkWallTest test{};
	test.AddSquareWith({}, in_front_of_the_lamp);

	test.scene.AddLight(l3d::PointLight{ .position = Lamp{}.position, .intensity = white * 20.0f });

	EXPECT_NE(test.Render().Middle(), black);
}

TEST(LocalShadow, SetLight_CanTurnItOnAndOffAndChangeTheKindOfLight)
{
	DarkWallTest test{};
	test.AddSquareWith({}, in_front_of_the_lamp);
	const l3d::LightHandle light = add_lamp(test.scene, { .casts_shadows = false });
	EXPECT_NE(test.Render().Middle(), black);

	for (const LampKind kind : { LampKind::NarrowSpot, LampKind::Point, LampKind::NarrowSpot, LampKind::WideSpot })
	{
		SCOPED_TRACE(static_cast<int>(kind));
		set_lamp(test.scene, light, { .kind = kind });
		EXPECT_EQ(test.Render().Middle(), black);

		set_lamp(test.scene, light, { .kind = kind, .casts_shadows = false });
		EXPECT_NE(test.Render().Middle(), black);
	}
}

TEST(LocalShadow, OfALampOrCasterThatMoves_FollowsThem)
{
	DarkWallTest test{};
	const l3d::InstanceHandle caster = test.AddSquareWith({}, in_front_of_the_lamp);
	const l3d::LightHandle light = add_lamp(test.scene, {});
	test.Render();

	set_lamp(test.scene, light, { .position = { 1.0f, 2.0f, 0.0f } });
	const RenderedImage with_moved_lamp = test.Render();
	test.scene.SetTransform(caster, l3d::Transform{ .position = { 0.75f, 1.5f, -1.0f }, .scale = white * 0.2f }.ToMatrix());
	const RenderedImage with_both_moved = test.Render();

	EXPECT_EQ(with_moved_lamp.At(-0.75f, 0.0f), black);
	EXPECT_NE(with_moved_lamp.Middle(), black);
	EXPECT_NE(with_both_moved.At(-0.75f, 0.0f), black);
	EXPECT_EQ(with_both_moved.Middle(), black);
}

/* The caster is in the way of the last lamp only, so the others light its shadow. There are more than fit in the first buffer. */
TEST(LocalShadow, OfManyLamps_IsOnlyWhereTheirLightIsBlocked)
{
	constexpr int lamp_count = 20;
	const Lamp unblocked_lamp{ .kind = LampKind::NarrowSpot, .position = { 0.0f, -2.0f, 0.0f } };
	DarkWallTest test{};
	test.AddSquareWith({}, in_front_of_the_lamp);
	std::vector<l3d::LightHandle> unblocked_lamps{};
	for (int i = 0; i < lamp_count; i++)
	{
		unblocked_lamps.push_back(add_lamp(test.scene, unblocked_lamp));
	}
	const l3d::LightHandle blocked_lamp = add_lamp(test.scene, {});
	EXPECT_NE(test.Render().Middle(), black);

	for (const l3d::LightHandle lamp : unblocked_lamps)
	{
		test.scene.RemoveLight(lamp);
	}
	EXPECT_EQ(test.Render().Middle(), black);

	test.scene.RemoveLight(blocked_lamp);
	add_lamp(test.scene, unblocked_lamp);
	const Pixel with_unblocked_lamp = test.Render().Middle();
	add_lamp(test.scene, {});
	EXPECT_NE(with_unblocked_lamp, black);
	EXPECT_EQ(test.Render().Middle(), with_unblocked_lamp);
}

TEST(LocalShadow, OfACutout_LetsLightThroughTheTransparentParts)
{
	DarkWallTest test{};
	const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(2, 1, { { 255, 255, 255, 0 }, { 255, 255, 255, 255 } }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
	test.AddSquareWith({ .base_color_texture = texture, .alpha_cutoff = 0.5f }, { .position = { 0.0f, 1.6f, -0.9f }, .scale = white * 0.5f });
	add_lamp(test.scene, {});

	const RenderedImage image = test.Render();

	EXPECT_NE(image.At(-0.25f, 0.0f), black);
	EXPECT_EQ(image.At(0.25f, 0.0f), black);
}

TEST(LocalShadow, OnATransparentSurface_IsThereToo)
{
	DarkWallTest test({ .roughness = 1.0f, .transparency = l3d::Transparency::Fade });
	const l3d::InstanceHandle caster = test.AddSquareWith({}, in_front_of_the_lamp);
	const lma::vec3 behind_the_wall{ 0.0f, 2.0f, -2.0f * wall_distance };
	add_lamp(test.scene, { .position = behind_the_wall });
	add_lamp(test.scene, {});

	EXPECT_EQ(test.Render().Middle(), black);
	test.scene.RemoveInstance(caster);
	EXPECT_NE(test.Render().Middle(), black);
}

/* The lamp is where the water in the middle of the view mirrors it */
TEST(LocalShadow, OnWater_HidesTheReflectionOfTheLamp)
{
	DarkTest test{};
	test.scene.water = l3d::Water{ .wind_speed = 0.0f, .wave_height = 0.0f, .scattering = {} };
	test.camera = { .position = { 0.0f, 2.0f, 2.0f }, .vertical_field_of_view = lma::Angle::FromDegrees(30.0f) };
	test.camera.LookAt({ 0.0f, 0.0f, 0.0f });
	add_lamp(test.scene, { .position = { 0.0f, 2.0f, -2.0f } });
	const Pixel without_caster = test.Render().Middle();

	test.AddSquareWith({}, { .position = { 0.0f, 1.8f, -1.8f }, .scale = white * 0.1f });

	EXPECT_NE(without_caster, black);
	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(LocalShadow, FarFromTheOrigin_LooksTheSame)
{
	const auto render_at = [](const lma::vec3& position)
	{
		DarkTest test{};
		const l3d::Transform wall{ .position = position + lma::vec3(0.0f, 0.0f, -wall_distance), .scale = white * (2.0f * wall_distance) };
		const l3d::Transform caster{ .position = position + in_front_of_the_lamp.position, .scale = in_front_of_the_lamp.scale };
		test.AddSquareWith({ .roughness = 1.0f }, wall);
		test.AddSquareWith({}, caster);
		add_lamp(test.scene, { .position = position + Lamp{}.position });
		test.camera.position = position;
		return test.Render();
	};

	const RenderedImage image = render_at({});
	const RenderedImage far_image = render_at({ 40000.0f, 3000.0f, -70000.0f });

	EXPECT_EQ(image.Middle(), black);
	for (const float x : { -0.7f, -0.1f, 0.0f, 0.1f, 0.7f })
	{
		SCOPED_TRACE(x);
		ExpectNear(far_image.At(x, 0.0f), image.At(x, 0.0f), 1);
	}
}

/* The range of a lamp decides whether its shadows are drawn */
TEST(LocalShadow, OfALampOutsideOfTheView_IsSeenInIt)
{
	DarkWallTest test{};
	const l3d::InstanceHandle caster = test.AddSquareWith({}, {});
	const l3d::LightHandle light = add_lamp(test.scene, {});
	for (const lma::vec3& position : { lma::vec3(0.0f, 0.0f, 3.0f), lma::vec3(12.0f, 0.0f, 0.0f), lma::vec3(-12.0f, 0.0f, 0.0f), lma::vec3(0.0f, 12.0f, 0.0f), lma::vec3(0.0f, -12.0f, 0.0f) })
	{
		const lma::vec3 middle_of_wall{ 0.0f, 0.0f, -wall_distance };
		const l3d::Transform next_to_the_lamp{ .position = position + (middle_of_wall - position) * 0.1f, .scale = white * 0.3f };
		set_lamp(test.scene, light, { .position = position });
		test.scene.SetTransform(caster, l3d::Transform{ .position = { 0.0f, 0.0f, 100.0f } }.ToMatrix());
		const Pixel without_caster = test.Render().Middle();
		test.scene.SetTransform(caster, next_to_the_lamp.ToMatrix());

		EXPECT_NE(without_caster, black);
		EXPECT_EQ(test.Render().Middle(), black);
	}
}

TEST(ViewSides, MayContain_IsWhetherASphereReachesIntoTheView)
{
	const l3d::Camera camera{ .position = { 10.0f, 20.0f, 30.0f }, .vertical_field_of_view = lma::Angle::FromDegrees(90.0f) };
	const l3d::ViewSides view_sides(l3d::CreateCameraView(camera, l3d::GetCameraRays(camera, 2.0f), {}));
	const auto may_be_in_view = [&](const lma::vec3& relative_center, float radius) { return view_sides.MayContain(camera.position + relative_center, radius); };

	EXPECT_TRUE(may_be_in_view({ 0.0f, 0.0f, -10.0f }, 0.1f));
	EXPECT_TRUE(may_be_in_view({ 19.0f, 0.0f, -10.0f }, 0.1f));
	EXPECT_TRUE(may_be_in_view({ 0.0f, 0.0f, 1.0f }, 1.5f));
	EXPECT_FALSE(may_be_in_view({ 0.0f, 0.0f, 10.0f }, 1.0f));

	/* The distance to the planes at the sides of the view is that along z, times the sine of half the angle of the view */
	for (const float sign : { -1.0f, 1.0f })
	{
		const float distance_above = 10.0f * std::sqrt(0.5f);
		EXPECT_FALSE(may_be_in_view({ 0.0f, sign * 20.0f, -10.0f }, 0.99f * distance_above));
		EXPECT_TRUE(may_be_in_view({ 0.0f, sign * 20.0f, -10.0f }, 1.01f * distance_above));

		const float distance_beside = 20.0f * std::sqrt(0.2f);
		EXPECT_FALSE(may_be_in_view({ sign * 40.0f, 0.0f, -10.0f }, 0.99f * distance_beside));
		EXPECT_TRUE(may_be_in_view({ sign * 40.0f, 0.0f, -10.0f }, 1.01f * distance_beside));
	}
}

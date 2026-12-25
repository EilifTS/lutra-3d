#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <cmath>
#include <ostream>
#include <string>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	constexpr float half_turn = static_cast<float>(lma::pi);
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };

	/* The sun shines down and away from the camera, so what is as far above the middle of the view as it is in front of the
	   wall has its shadow there */
	struct ShadowTest : SceneTest
	{
		explicit ShadowTest(float wall_distance = 4.0f)
		{
			scene.lighting = { .sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) };
			MoveWall(wall_distance);
		}

		void MoveWall(float distance)
		{
			scene.SetTransform(wall, l3d::Transform{ .position = { 0.0f, 0.0f, -distance }, .scale = white * (2.0f * distance) }.ToMatrix());
		}

		l3d::InstanceHandle AddSquareWith(const l3d::Material& material, const l3d::Transform& transform)
		{
			return scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}

		l3d::InstanceHandle wall{ AddSquareWith({}, {}) };
	};
}

struct ShadowCaster
{
	std::string name{};
	l3d::Transform transform{};

	friend void PrintTo(const ShadowCaster& caster, std::ostream* stream) { *stream << caster.name; }
};

static std::string get_name(const testing::TestParamInfo<ShadowCaster>& test)
{
	return test.param.name;
}

class ShadowCasterInFrontOfTheSun : public testing::TestWithParam<ShadowCaster>
{
};

TEST_P(ShadowCasterInFrontOfTheSun, Render_ShadesTheMiddleOfTheWall)
{
	ShadowTest test{};
	test.AddSquareWith({}, GetParam().transform);

	const RenderedImage image = test.Render();

	EXPECT_EQ(image.Middle(), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
	EXPECT_NE(image.At(0.0f, -0.5f), black);
}

INSTANTIATE_TEST_SUITE_P(, ShadowCasterInFrontOfTheSun, testing::Values(
	ShadowCaster{ "NearTheWall", { .position = { 0.0f, 1.0f, -3.0f }, .scale = white * 0.4f } },
	ShadowCaster{ "OutsideOfTheView", { .position = { 0.0f, 4.0f, 0.0f }, .scale = white * 0.4f } },
	ShadowCaster{ "FarAwayTowardsTheSun", { .position = { 0.0f, 1000.0f, 996.0f }, .scale = white * 0.4f } },
	ShadowCaster{ "WithItsBackToTheSun", { .position = { 0.0f, 4.0f, 0.0f }, .rotation = lma::quat::RotationY(half_turn), .scale = white * 0.4f } }),
	get_name);

class ShadowCasterElsewhere : public testing::TestWithParam<ShadowCaster>
{
};

TEST_P(ShadowCasterElsewhere, Render_DoesNotShadeTheMiddleOfTheWall)
{
	ShadowTest test{};
	const Pixel without_caster = test.Render().Middle();
	test.AddSquareWith({}, GetParam().transform);

	EXPECT_NE(without_caster, black);
	EXPECT_EQ(test.Render().Middle(), without_caster);
}

INSTANTIATE_TEST_SUITE_P(, ShadowCasterElsewhere, testing::Values(
	ShadowCaster{ "BehindTheWall", { .position = { 0.0f, -1.0f, -5.0f }, .scale = white * 0.4f } },
	ShadowCaster{ "NextToTheLight", { .position = { 2.0f, 4.0f, 0.0f }, .scale = white * 0.4f } },
	ShadowCaster{ "AlongTheOppositeOfTheLight", { .position = { 0.0f, -4.0f, 0.0f }, .scale = white * 0.4f } }),
	get_name);

TEST(Shadow, AtEveryDistance_IsWhereTheCasterIs)
{
	ShadowTest test{};
	const l3d::InstanceHandle caster = test.AddSquareWith({}, {});
	for (const float distance : { 0.5f, 2.0f, 6.0f, 20.0f, 60.0f, 85.0f })
	{
		test.MoveWall(distance);
		test.scene.SetTransform(caster, l3d::Transform{ .position = { 0.0f, distance, 0.0f }, .scale = white * (0.1f * distance) }.ToMatrix());

		const RenderedImage image = test.Render();

		SCOPED_TRACE(distance);
		EXPECT_EQ(image.Middle(), black);
		EXPECT_NE(image.At(0.2f, 0.0f), black);
		EXPECT_NE(image.At(-0.2f, 0.0f), black);
	}
}

TEST(Shadow, FurtherAwayThanTheShadowDistance_IsNotThere)
{
	for (const float shadow_distance : { 0.0f, 3.9f })
	{
		ShadowTest test(4.0f);
		test.scene.lighting.sun.shadow_distance = shadow_distance;
		const Pixel without_caster = test.Render().Middle();
		test.AddSquareWith({}, { .position = { 0.0f, 4.0f, 0.0f } });

		SCOPED_TRACE(shadow_distance);
		EXPECT_NE(without_caster, black);
		EXPECT_EQ(test.Render().Middle(), without_caster);
	}
}

TEST(Shadow, OfAnInstanceThatMoves_FollowsIt)
{
	ShadowTest test{};
	const l3d::InstanceHandle caster = test.AddSquareWith({}, { .position = { 0.0f, 4.0f, 0.0f }, .scale = white * 0.4f });
	test.Render();

	test.scene.SetTransform(caster, l3d::Transform{ .position = { 2.0f, 4.0f, 0.0f }, .scale = white * 0.4f }.ToMatrix());
	const RenderedImage image = test.Render();

	EXPECT_NE(image.Middle(), black);
	EXPECT_EQ(image.At(0.5f, 0.0f), black);
}

TEST(Shadow, OfACutout_LetsLightThroughTheTransparentParts)
{
	ShadowTest test{};
	const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(2, 1, { { 255, 255, 255, 0 }, { 255, 255, 255, 255 } }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
	test.AddSquareWith({ .base_color_texture = texture, .alpha_cutoff = 0.5f }, { .position = { 0.0f, 4.0f, 0.0f }, .scale = white * 2.0f });

	const RenderedImage image = test.Render();

	EXPECT_NE(image.At(-0.25f, 0.0f), black);
	EXPECT_EQ(image.At(0.25f, 0.0f), black);
}

TEST(Shadow, WithACameraFarFromTheOrigin_LooksTheSame)
{
	const auto render_at = [](const lma::vec3& position)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) };
		test.camera.position = position;
		const l3d::MeshHandle square = AddSquare(test.scene);
		const l3d::MaterialHandle material = test.scene.AddMaterial({});
		test.scene.AddInstance({ .mesh = square, .material = material, .transform = l3d::Transform{ .position = position + lma::vec3(0.0f, 0.0f, -4.0f), .scale = white * 8.0f }.ToMatrix() });
		test.scene.AddInstance({ .mesh = square, .material = material, .transform = l3d::Transform{ .position = position + lma::vec3(0.0f, 4.0f, 0.0f) }.ToMatrix() });
		return test.Render();
	};

	const RenderedImage image = render_at({});
	const RenderedImage far_image = render_at({ 40000.0f, 3000.0f, -70000.0f });

	EXPECT_EQ(image.Middle(), black);
	for (const float x : { -0.5f, -0.2f, 0.0f, 0.2f, 0.5f })
	{
		SCOPED_TRACE(x);
		ExpectNear(far_image.At(x, 0.0f), image.At(x, 0.0f), 1);
	}
}

TEST(Shadow, NearTheShadowDistance_IsFaded)
{
	ShadowTest test(4.0f);
	const Pixel without_caster = test.Render().Middle();
	test.AddSquareWith({}, { .position = { 0.0f, 4.0f, 0.0f } });
	test.scene.lighting.sun.shadow_distance = 4.2f;

	const Pixel pixel = test.Render().Middle();

	EXPECT_GT(pixel.r, black.r);
	EXPECT_LT(pixel.r, without_caster.r);
}

namespace
{
	/* The ground from straight above, where the upper right quarter of the view is in the shadow of a corner. A texel of the
	   shadow map is about as large as two pixels. */
	struct ShadowCornerTest : SceneTest
	{
		static constexpr float camera_height = 50.0f;

		ShadowCornerTest()
		{
			camera.vertical_field_of_view = lma::Angle::FromDegrees(2.0f);
			camera.rotation = lma::quat::RotationX(-0.5f * half_turn);
			scene.lighting = { .sun = { .direction = { -0.3f, -1.0f, -0.2f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) };

			const l3d::MeshHandle square = AddSquare(scene);
			const l3d::MaterialHandle material = scene.AddMaterial({});
			const lma::quat facing_up = lma::quat::RotationX(-0.5f * half_turn);
			scene.AddInstance({ .mesh = square, .material = material, .transform = l3d::Transform{ .rotation = facing_up, .scale = white * 100.0f }.ToMatrix() });
			scene.AddInstance({ .mesh = square, .material = material, .transform = l3d::Transform{ .position = { 13.0f, 10.0f, -8.0f }, .rotation = facing_up, .scale = white * 10.0f }.ToMatrix() });
		}

		RenderedImage RenderFrom(float x)
		{
			camera.position = { x, camera_height, 0.0f };
			return Render();
		}

		float PixelSize() const { return 2.0f * camera_height * std::tan(0.5f * camera.vertical_field_of_view.ToRadians()) / RenderedImage::size; }
	};
}

TEST(Shadow, AtItsEdges_GetsDarkerGradually)
{
	ShadowCornerTest test{};

	const RenderedImage image = test.RenderFrom(0.0f);

	EXPECT_EQ(image.At(0.9f, 0.9f), black);
	EXPECT_NE(image.At(-0.9f, 0.9f), black);
	EXPECT_NE(image.At(0.9f, -0.9f), black);
	constexpr u32 last = RenderedImage::size - 1;
	constexpr int largest_step = 60;
	constexpr int rounding = 1;
	for (u32 i = 0; i < last; i++)
	{
		const int step_to_the_right = image.pixels[i].r - image.pixels[i + 1].r;
		const int step_up = image.pixels[(i + 1) * RenderedImage::size + last].r - image.pixels[i * RenderedImage::size + last].r;

		SCOPED_TRACE(i);
		EXPECT_GE(step_to_the_right, -rounding);
		EXPECT_LT(step_to_the_right, largest_step);
		EXPECT_GE(step_up, -rounding);
		EXPECT_LT(step_up, largest_step);
	}
}

TEST(Shadow, WithACameraThatMoves_KeepsItsEdges)
{
	ShadowCornerTest test{};
	const RenderedImage image = test.RenderFrom(0.0f);

	for (const u32 moved_pixels : { 1u, 2u, 3u, 5u })
	{
		const RenderedImage moved_image = test.RenderFrom(test.PixelSize() * static_cast<float>(moved_pixels));

		SCOPED_TRACE(moved_pixels);
		for (u32 row = 0; row < RenderedImage::size; row++)
		{
			for (u32 column = moved_pixels; column < RenderedImage::size; column++)
			{
				constexpr int tolerance = 3;
				ExpectNear(moved_image.pixels[row * RenderedImage::size + column - moved_pixels], image.pixels[row * RenderedImage::size + column], tolerance);
			}
		}
	}
}

/* In degrees between the sunlight and straight down */
class SunAngle : public testing::TestWithParam<int>
{
};

TEST_P(SunAngle, OnGroundWithNothingAboveIt_LeavesNoShadows)
{
	const float angle = lma::Angle::FromDegrees(static_cast<float>(GetParam())).ToRadians();
	const lma::vec3 direction{ -0.8f * std::sin(angle), -std::cos(angle), -0.6f * std::sin(angle) };
	SceneTest test{};
	test.camera.position = { 0.0f, 2.0f, 0.0f };
	test.camera.LookAt({ 3.0f, 0.0f, -4.0f });
	test.scene.lighting = { .sun = { .direction = direction, .illuminance = white * (2.0f / std::cos(angle)) }, .sky = l3d::Sky::Uniform({}) };
	const l3d::Transform ground{ .rotation = lma::quat::RotationX(-0.5f * half_turn), .scale = white * 300.0f };
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({ .roughness = 1.0f }), .transform = ground.ToMatrix() });

	const RenderedImage image = test.Render();
	test.scene.lighting.sun.shadow_distance = 0.0f;
	const RenderedImage image_without_shadows = test.Render();

	EXPECT_NE(image_without_shadows.Middle(), black);
	for (size_t i = 0; i < image.pixels.size(); i++)
	{
		ExpectNear(image.pixels[i], image_without_shadows.pixels[i], 1);
	}
}

INSTANTIATE_TEST_SUITE_P(Shadow, SunAngle, testing::Values(0, 20, 45, 70, 85));

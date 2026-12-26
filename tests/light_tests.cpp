#include <gtest/gtest.h>
#include "SceneRendering.h"
#include "VectorComparison.h"
#include <cmath>
#include <ostream>
#include <span>
#include <string>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Lighting darkness{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };

	/* A wall that fills the view, without any light on it */
	struct WallTest : SceneTest
	{
		explicit WallTest(float wall_distance = 4.0f, const l3d::Material& material = { .roughness = 1.0f })
		{
			scene.lighting = darkness;
			const l3d::Transform transform{ .position = { 0.0f, 0.0f, -wall_distance }, .scale = white * (2.0f * wall_distance) };
			scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}
	};

	/* The middle of a wall that the sun shines straight on */
	Pixel RenderWallInTheSun(float illuminance)
	{
		WallTest test{};
		test.scene.lighting.sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = white * illuminance, .shadow_distance = 0.0f };
		return test.Render().Middle();
	}

	constexpr float far_range = 1000.0f;
	const lma::vec3 into_the_view{ 0.0f, 0.0f, -1.0f };
}

TEST(Light, PointLight_GetsWeakerAsTheSquareOfTheDistance)
{
	const Pixel expected = RenderWallInTheSun(2.0f);
	WallTest test{};
	const l3d::LightHandle light = test.scene.AddLight(l3d::PointLight{});
	for (const float distance : { 0.5f, 1.0f, 2.0f })
	{
		test.scene.SetLight(light, l3d::PointLight{ .position = { 0.0f, 0.0f, -4.0f + distance }, .intensity = white * (2.0f * distance * distance), .range = far_range });

		SCOPED_TRACE(distance);
		ExpectNear(test.Render().Middle(), expected, 1);
	}
}

TEST(Light, PointLight_ShinesInEveryDirection)
{
	SceneTest test{};
	test.scene.lighting = darkness;
	const l3d::MaterialHandle material = test.scene.AddMaterial({ .roughness = 1.0f });
	for (const lma::vec3& position : { lma::vec3(3.0f, 0.0f, -4.0f), lma::vec3(-3.0f, 0.0f, -4.0f), lma::vec3(0.0f, 3.0f, -4.0f), lma::vec3(0.0f, -3.0f, -4.0f) })
	{
		const l3d::MeshHandle mesh = AddSquare(test.scene, { .normal = (position - lma::vec3(0.0f, 0.0f, -4.0f)).GetNormalized() });
		const l3d::InstanceHandle square = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -4.0f } }.ToMatrix() });
		const l3d::LightHandle light = test.scene.AddLight(l3d::PointLight{ .position = position, .intensity = white * 20.0f });

		EXPECT_NE(test.Render().Middle(), black);

		test.scene.RemoveInstance(square);
		test.scene.RemoveLight(light);
	}
}

TEST(Light, SpotLight_CanPointInEveryDirection)
{
	SceneTest test{};
	test.scene.lighting = darkness;
	const l3d::MaterialHandle material = test.scene.AddMaterial({ .roughness = 1.0f });
	for (const lma::vec3& direction : { lma::vec3(1.0f, 0.0f, 0.0f), lma::vec3(-1.0f, 0.0f, 0.0f), lma::vec3(0.0f, 1.0f, 0.0f), lma::vec3(0.0f, -1.0f, 0.0f) })
	{
		const lma::vec3 square_position{ 0.0f, 0.0f, -4.0f };
		const l3d::MeshHandle mesh = AddSquare(test.scene, { .normal = direction * -1.0f });
		const l3d::InstanceHandle square = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = l3d::Transform{ .position = square_position }.ToMatrix() });
		const l3d::LightHandle light = test.scene.AddLight(l3d::SpotLight{ .position = square_position - direction * 3.0f, .direction = direction, .intensity = white * 20.0f });

		SCOPED_TRACE(testing::Message() << direction.x() << ", " << direction.y());
		EXPECT_NE(test.Render().Middle(), black);

		test.scene.RemoveInstance(square);
		test.scene.RemoveLight(light);
	}
}

TEST(Light, BehindTheSurface_DoesNotLightIt)
{
	WallTest test{};
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -5.0f }, .intensity = white * 10.0f });

	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(Light, AtTheSurface_DoesNotBreakTheImage)
{
	WallTest test{};
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -4.0f } });
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * 4.0f });

	EXPECT_NE(test.Render().Middle(), black);
}

TEST(Light, NearTheRange_FadesOut)
{
	WallTest test{};
	const l3d::LightHandle light = test.scene.AddLight(l3d::PointLight{});
	const auto render_with_range = [&](float range)
	{
		test.scene.SetLight(light, l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * 8.0f, .range = range });
		return test.Render().Middle();
	};

	EXPECT_EQ(render_with_range(1.99f), black);
	EXPECT_GT(render_with_range(2.5f).r, black.r);
	EXPECT_LT(render_with_range(2.5f).r, render_with_range(far_range).r);
}

TEST(Light, SpotLight_IsAsBrightAsAPointLightInsideOfTheCone)
{
	const lma::vec3 position{ 0.0f, 0.0f, -2.0f };
	WallTest point_light_test{};
	point_light_test.scene.AddLight(l3d::PointLight{ .position = position, .intensity = white * 8.0f });
	WallTest spot_light_test{};
	spot_light_test.scene.AddLight(l3d::SpotLight{ .position = position, .direction = into_the_view * 3.0f, .intensity = white * 8.0f });

	/* The light is two units from a wall that is seen eight units wide, so 0.2 is at an angle of 22 degrees from it */
	const RenderedImage in_point_light = point_light_test.Render();
	const RenderedImage in_spot_light = spot_light_test.Render();

	for (const float x : { -0.2f, 0.0f, 0.2f })
	{
		SCOPED_TRACE(x);
		EXPECT_EQ(in_spot_light.At(x, 0.0f), in_point_light.At(x, 0.0f));
	}
}

/* The shape that is drawn for a light has many parts, which have to meet without gaps or pixels that are lit twice */
TEST(Light, EveryPixel_IsLitOnce)
{
	const lma::vec3 position{ 0.3f, 0.2f, -2.0f };
	WallTest test{};
	const l3d::LightHandle light = test.scene.AddLight(l3d::PointLight{ .position = position, .intensity = white * 30.0f, .range = far_range });
	const RenderedImage in_point_light = test.Render();

	/* The corners of the wall are 72 degrees from the first direction, and inside of the inner angle for both */
	for (const lma::vec3& direction : { into_the_view, lma::vec3(0.1f, -0.05f, -1.0f) })
	{
		test.scene.SetLight(light, l3d::SpotLight{
			.position = position,
			.direction = direction,
			.intensity = white * 30.0f,
			.range = far_range,
			.inner_angle = lma::Angle::FromDegrees(85.0f),
			.outer_angle = lma::Angle::FromDegrees(89.0f),
		});
		EXPECT_EQ(test.Render().pixels, in_point_light.pixels);
	}
}

TEST(Light, InFrontOfTheSky_DoesNotChangeIt)
{
	SceneTest test{};
	test.scene.lighting = darkness;
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * 100.0f, .range = far_range });

	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(Light, SpotLight_FadesOutBetweenItsAngles)
{
	WallTest test{};
	test.scene.AddLight(l3d::SpotLight{
		.position = { 0.0f, 0.0f, -2.0f },
		.direction = into_the_view,
		.intensity = white * 8.0f,
		.inner_angle = lma::Angle::FromDegrees(10.0f),
		.outer_angle = lma::Angle::FromDegrees(40.0f),
	});

	/* These are 0, 27 and 45 degrees from the direction */
	const RenderedImage image = test.Render();
	const Pixel in_the_middle = image.At(0.0f, 0.0f);
	const Pixel near_the_edge = image.At(0.0f, 0.25f);
	const Pixel outside = image.At(0.0f, 0.5f);

	EXPECT_LT(near_the_edge.r, in_the_middle.r);
	EXPECT_GT(near_the_edge.r, outside.r);
	EXPECT_EQ(outside, black);
}

struct PlacedLight
{
	std::string name{};
	l3d::SpotLight light{};
	float wall_distance{ 4.0f };
	bool is_point_light{};

	friend void PrintTo(const PlacedLight& placed_light, std::ostream* stream) { *stream << placed_light.name; }
};

class LightReach : public testing::TestWithParam<PlacedLight>
{
};

TEST_P(LightReach, Render_LightsEveryPixelInsideOfTheRangeAndAngle)
{
	const l3d::SpotLight& light = GetParam().light;
	WallTest test(GetParam().wall_distance);
	if (GetParam().is_point_light)
	{
		test.scene.AddLight(l3d::PointLight{ .position = light.position, .intensity = light.intensity, .range = light.range });
	}
	else
	{
		test.scene.AddLight(light);
	}

	const RenderedImage image = test.Render();

	u32 lit_pixel_count = 0;
	for (u32 row = 0; row < RenderedImage::size; row++)
	{
		for (u32 column = 0; column < RenderedImage::size; column++)
		{
			const float x = 2.0f * (column + 0.5f) / RenderedImage::size - 1.0f;
			const float y = 1.0f - 2.0f * (row + 0.5f) / RenderedImage::size;
			const lma::vec3 from_light = lma::vec3(x, y, -1.0f) * GetParam().wall_distance - light.position;
			const float distance = from_light.Length();
			const float cosine = lma::vec3::Dot(from_light, light.direction.GetNormalized()) / distance;
			const bool is_in_cone = GetParam().is_point_light || cosine > std::cos(light.outer_angle.ToRadians()) + 0.02f;
			const bool is_outside_of_cone = !GetParam().is_point_light && cosine < std::cos(light.outer_angle.ToRadians()) - 0.001f;
			const Pixel pixel = image.pixels[row * RenderedImage::size + column];

			SCOPED_TRACE(testing::Message() << "column " << column << ", row " << row);
			if (distance < 0.93f * light.range && is_in_cone)
			{
				EXPECT_GT(pixel.r, 0);
				lit_pixel_count++;
			}
			else if (distance > light.range || is_outside_of_cone)
			{
				EXPECT_EQ(pixel, black);
			}
		}
	}
	EXPECT_GT(lit_pixel_count, 0u);
}

INSTANTIATE_TEST_SUITE_P(, LightReach, testing::Values(
	PlacedLight{ "InTheMiddle", { .position = { 0.0f, 0.0f, -3.0f }, .intensity = white * 50.0f, .range = 2.0f }, 4.0f, true },
	PlacedLight{ "Small", { .position = { 1.3f, -0.7f, -3.9f }, .intensity = white * 50.0f, .range = 0.3f }, 4.0f, true },
	PlacedLight{ "AtTheEdgeOfTheView", { .position = { -4.5f, 2.0f, -3.5f }, .intensity = white * 50.0f, .range = 1.5f }, 4.0f, true },
	PlacedLight{ "BehindTheCamera", { .position = { 0.5f, 0.2f, 1.0f }, .intensity = white * 500.0f, .range = 6.0f }, 4.0f, true },
	PlacedLight{ "NearTheCamera", { .position = { 0.0f, 0.0f, -0.1f }, .intensity = white * 5.0f, .range = 0.4f }, 0.3f, true },
	PlacedLight{ "FarAway", { .position = { 100.0f, 200.0f, -2900.0f }, .intensity = white * 50000000.0f, .range = 1000.0f }, 3000.0f, true },
	PlacedLight{ "NarrowSpot", { .position = { 3.0f, 3.0f, -1.0f }, .direction = { -2.0f, -2.0f, -3.0f }, .intensity = white * 500.0f, .range = 9.0f, .inner_angle = lma::Angle::FromDegrees(5.0f), .outer_angle = lma::Angle::FromDegrees(12.0f) } },
	PlacedLight{ "WideSpot", { .position = { -1.0f, 0.0f, -3.0f }, .direction = { 1.0f, 0.5f, -0.5f }, .intensity = white * 5000.0f, .range = 5.0f, .inner_angle = lma::Angle::FromDegrees(50.0f), .outer_angle = lma::Angle::FromDegrees(80.0f) } },
	PlacedLight{ "SpotFromOutsideOfTheView", { .position = { 9.0f, 0.0f, -2.0f }, .direction = { -8.0f, 0.0f, -2.0f }, .intensity = white * 5000.0f, .range = 15.0f, .inner_angle = lma::Angle::FromDegrees(10.0f), .outer_angle = lma::Angle::FromDegrees(20.0f) } }),
	[](const testing::TestParamInfo<PlacedLight>& test) { return test.param.name; });

TEST(Light, WithACameraThatIsMovedAndTurned_LooksTheSame)
{
	const auto render_with = [](const lma::vec3& position, const lma::quat& rotation)
	{
		SceneTest test{};
		test.scene.lighting = darkness;
		test.camera.position = position;
		test.camera.rotation = rotation;
		const lma::mat4 camera_to_scene = rotation.ToMat4();
		const l3d::Transform wall{ .position = position + TransformPosition(camera_to_scene, { 0.0f, 0.0f, -4.0f }), .rotation = rotation, .scale = white * 8.0f };
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({ .roughness = 1.0f }), .transform = wall.ToMatrix() });
		test.scene.AddLight(l3d::SpotLight{
			.position = position + TransformPosition(camera_to_scene, { 1.0f, 0.5f, -2.0f }),
			.direction = TransformPosition(camera_to_scene, { -0.2f, 0.0f, -1.0f }),
			.intensity = white * 8.0f,
		});
		return test.Render();
	};

	const RenderedImage image = render_with({}, {});
	const RenderedImage turned_image = render_with({ 30.0f, 4.0f, -7.0f }, lma::quat::RotationY(2.0f) * lma::quat::RotationX(0.5f));

	EXPECT_NE(image.At(0.17f, 0.12f), black);
	for (const float x : { -0.5f, -0.2f, 0.0f, 0.17f, 0.4f })
	{
		SCOPED_TRACE(x);
		ExpectNear(turned_image.At(x, 0.12f), image.At(x, 0.12f), 2);
	}
}

/* More than what fits in the first buffers of a scene */
TEST(Light, Thousands_LightTheirOwnPartOfTheWall)
{
	constexpr int count_per_side = 40;
	WallTest test{};
	for (int row = 0; row < count_per_side; row++)
	{
		for (int column = 0; column < count_per_side; column++)
		{
			const bool is_on = (row / 10 + column / 10) % 2 == 0;
			const float spacing = 8.0f / count_per_side;
			const lma::vec3 position{ spacing * (column + 0.5f) - 4.0f, 4.0f - spacing * (row + 0.5f), is_on ? -3.9f : -3.0f };
			test.scene.AddLight(l3d::PointLight{ .position = position, .intensity = white * 0.1f, .range = 0.4f });
		}
	}

	const RenderedImage image = test.Render();

	/* The view has four by four squares of lights */
	for (int row = 0; row < 4; row++)
	{
		for (int column = 0; column < 4; column++)
		{
			const Pixel pixel = image.At(-0.75f + 0.5f * column, 0.75f - 0.5f * row);

			SCOPED_TRACE(testing::Message() << "column " << column << ", row " << row);
			EXPECT_EQ(pixel != black, (row + column) % 2 == 0);
		}
	}
}

TEST(Light, SeveralAtTheSamePlace_AreAdded)
{
	WallTest test{};
	for (int i = 0; i < 40; i++)
	{
		test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -3.0f }, .intensity = white * 0.05f, .range = far_range });
	}

	ExpectNear(test.Render().Middle(), RenderWallInTheSun(2.0f), 1);
}

TEST(Light, SetLight_ReplacesIt)
{
	WallTest test{};
	const l3d::LightHandle light = test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = { 8.0f, 0.0f, 0.0f } });
	const Pixel before = test.Render().Middle();

	test.scene.SetLight(light, l3d::SpotLight{ .position = { 0.0f, 0.0f, -2.0f }, .direction = into_the_view, .intensity = { 0.0f, 8.0f, 0.0f } });
	const RenderedImage after = test.Render();

	EXPECT_GT(before.r, before.g);
	EXPECT_GT(after.Middle().g, after.Middle().r);
	EXPECT_EQ(after.At(0.9f, 0.0f), black);
}

TEST(Light, SetLights_IsTheSameAsSettingEach)
{
	WallTest test{};
	WallTest expected{};
	const l3d::PointLight left{ .position = { -2.0f, 0.0f, -3.0f }, .intensity = { 2.0f, 0.0f, 0.0f } };
	const l3d::PointLight right{ .position = { 2.0f, 0.0f, -3.0f }, .intensity = { 0.0f, 2.0f, 0.0f } };
	const l3d::SpotLight up{ .position = { 0.0f, 2.0f, -3.0f }, .direction = into_the_view, .intensity = { 0.0f, 0.0f, 2.0f } };
	const l3d::SpotLight down{ .position = { 0.0f, -2.0f, -3.0f }, .direction = into_the_view, .intensity = { 2.0f, 2.0f, 0.0f } };
	std::vector<l3d::LightHandle> lights{};
	for (int i = 0; i < 4; i++)
	{
		lights.push_back(test.scene.AddLight(l3d::PointLight{}));
	}

	test.scene.SetLights(std::span(lights).first(2), std::vector{ left, right });
	test.scene.SetLights(std::span(lights).last(2), std::vector{ up, down });
	expected.scene.AddLight(left);
	expected.scene.AddLight(right);
	expected.scene.AddLight(up);
	expected.scene.AddLight(down);

	const RenderedImage image = test.Render();
	EXPECT_NE(image.At(-0.5f, 0.0f), black);
	EXPECT_EQ(image.pixels, expected.Render().pixels);
}

TEST(Light, RemoveLight_LeavesTheOthers)
{
	WallTest test{};
	const l3d::LightHandle left = test.scene.AddLight(l3d::PointLight{ .position = { -2.0f, 0.0f, -3.0f }, .intensity = white * 2.0f, .range = 2.0f });
	const l3d::LightHandle right = test.scene.AddLight(l3d::PointLight{ .position = { 2.0f, 0.0f, -3.0f }, .intensity = white * 2.0f, .range = 2.0f });
	test.Render();

	test.scene.RemoveLight(left);
	const RenderedImage image = test.Render();

	EXPECT_FALSE(test.scene.Contains(left));
	EXPECT_TRUE(test.scene.Contains(right));
	EXPECT_EQ(image.At(-0.5f, 0.0f), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
}

TEST(Light, AddedAfterUploadChanges_IsNotSeenYet)
{
	WallTest test{};
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * 8.0f });
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	EXPECT_EQ(DownloadImage(test.ctx, target).Middle(), black);
	EXPECT_NE(test.Render().Middle(), black);
}

/* These are brighter than what the target that the light is added up in can hold */
TEST(Light, TooBrightToStore_IsWhite)
{
	const l3d::Material mirror{ .metallic = 1.0f, .roughness = 0.0f };
	WallTest sun_test(4.0f, mirror);
	sun_test.scene.lighting.sun = { .direction = into_the_view, .illuminance = white * 1000.0f, .shadow_distance = 0.0f };
	WallTest light_test(4.0f, mirror);
	light_test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * 1000.0f });

	EXPECT_GT(sun_test.Render().Middle().r, 250);
	EXPECT_GT(light_test.Render().Middle().r, 250);
}

TEST(LightDeathTest, SetLights_WithTooFewValues_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const std::vector<l3d::LightHandle> lights = { test.scene.AddLight(l3d::PointLight{}), test.scene.AddLight(l3d::PointLight{}) };

	EXPECT_DEATH(test.scene.SetLights(lights, std::vector{ l3d::PointLight{} }), "There are 1 values for 2 lights");
	EXPECT_DEATH(test.scene.SetLights(lights, std::vector{ l3d::SpotLight{} }), "There are 1 values for 2 lights");
}

TEST(LightDeathTest, AddLight_WithAnImpossibleReach_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.AddLight(l3d::PointLight{ .range = 0.0f }), "The range of a light has to be more than 0");
	EXPECT_DEATH(test.scene.AddLight(l3d::SpotLight{ .range = -1.0f }), "The range of a light has to be more than 0");
	EXPECT_DEATH(test.scene.AddLight(l3d::PointLight{ .casts_shadows = true, .shadow_start = 0.0f }), "The shadows of a light have to start between it and its range");
	EXPECT_DEATH(test.scene.AddLight(l3d::SpotLight{ .range = 1.0f, .casts_shadows = true, .shadow_start = 1.0f }), "The shadows of a light have to start between it and its range");
}

TEST(LightDeathTest, SetLight_WithAnImpossibleCone_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::LightHandle light = test.scene.AddLight(l3d::SpotLight{});
	const auto create_light = [](float inner_degrees, float outer_degrees)
	{
		return l3d::SpotLight{ .inner_angle = lma::Angle::FromDegrees(inner_degrees), .outer_angle = lma::Angle::FromDegrees(outer_degrees) };
	};

	EXPECT_DEATH(test.scene.SetLight(light, create_light(40.0f, 30.0f)), "The inner angle of a spot light is larger than the outer one");
	EXPECT_DEATH(test.scene.SetLight(light, create_light(40.0f, 100.0f)), "The outer angle of a spot light is more than 90 degrees");
}

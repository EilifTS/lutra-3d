#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <cmath>
#include <string>
#include <vector>

namespace
{
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	constexpr float sway_of_a_pole = 0.8f;

	/* One meter high, with its foot at the origin of the mesh */
	l3d::MeshHandle add_pole(l3d::Scene& scene)
	{
		constexpr u32 segment_count = 16;
		constexpr float half_width = 0.05f;
		std::vector<l3d::Vertex> vertices{};
		std::vector<u32> indices{};
		for (u32 i = 0; i <= segment_count; i++)
		{
			const float height = static_cast<float>(i) / segment_count;
			vertices.push_back({ .position = { -half_width, height, 0.0f }, .normal = { 0.0f, 0.0f, 1.0f } });
			vertices.push_back({ .position = { half_width, height, 0.0f }, .normal = { 0.0f, 0.0f, 1.0f } });
		}
		for (u32 i = 0; i < segment_count; i++)
		{
			const u32 left = 2 * i;
			indices.insert(indices.end(), { left, left + 1, left + 3, left, left + 3, left + 2 });
		}
		return scene.AddMesh(vertices, indices);
	}

	/* The wind blows to the right of the camera */
	struct WindTest : SceneTest
	{
		WindTest()
		{
			scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };
			scene.wind.direction = { 1.0f, 0.0f };
		}

		l3d::InstanceHandle AddPole(const l3d::Material& material, const lma::vec3& foot)
		{
			return scene.AddInstance({ .mesh = add_pole(scene), .material = scene.AddMaterial(material), .transform = l3d::Transform{ .position = foot }.ToMatrix() });
		}

		RenderedImage RenderWithWindSpeed(float speed)
		{
			scene.wind.speed = speed;
			return Render();
		}
	};

	const l3d::Material glowing{ .base_color = {}, .roughness = 1.0f, .emissive = white, .sway = sway_of_a_pole };

	/* With its middle in the middle of the image, and half as high as it */
	const lma::vec3 in_the_view{ 0.0f, -0.5f, -1.0f };

	/* Where the bright pixels of a row are on average, or NaN without any. In pixels from the left. */
	float GetBrightColumn(const RenderedImage& image, u32 row)
	{
		float sum = 0.0f;
		float count = 0.0f;
		for (u32 column = 0; column < RenderedImage::size; column++)
		{
			if (image.pixels[row * RenderedImage::size + column].r > 128)
			{
				sum += static_cast<float>(column);
				count += 1.0f;
			}
		}
		return sum / count;
	}

	/* The first row from the top with a bright pixel, or the size of the image without any */
	u32 GetHighestBrightRow(const RenderedImage& image)
	{
		u32 row = 0;
		while (row < RenderedImage::size && std::isnan(GetBrightColumn(image, row)))
		{
			row++;
		}
		return row;
	}

	constexpr float middle_column = RenderedImage::size / 2;
	constexpr u32 middle_row = RenderedImage::size / 2;
	constexpr u32 foot_row = 3 * RenderedImage::size / 4 - 1;
	constexpr float pixels_per_meter = RenderedImage::size / 2.0f;
}

TEST(Wind, WithoutSway_MovesNothing)
{
	WindTest test{};
	l3d::Material stiff = glowing;
	stiff.sway = 0.0f;
	test.AddPole(stiff, in_the_view);

	const RenderedImage without_wind = test.RenderWithWindSpeed(0.0f);

	EXPECT_EQ(test.RenderWithWindSpeed(30.0f).pixels, without_wind.pixels);
}

TEST(Wind, WithSway_BendsMoreTheHigherAboveTheFoot)
{
	WindTest test{};
	test.AddPole(glowing, in_the_view);

	const RenderedImage image = test.RenderWithWindSpeed(5.0f);

	const float shift_of_the_top = GetBrightColumn(image, GetHighestBrightRow(image)) - middle_column;
	const float shift_of_the_middle = GetBrightColumn(image, middle_row) - middle_column;
	const float shift_of_the_foot = GetBrightColumn(image, foot_row) - middle_column;
	EXPECT_NEAR(shift_of_the_foot, 0.0f, 0.5f);
	EXPECT_GT(shift_of_the_middle, 1.0f);
	EXPECT_GT(shift_of_the_top, 3.0f * shift_of_the_middle);
	EXPECT_LT(shift_of_the_top, sway_of_a_pole * pixels_per_meter);
}

TEST(Wind, FromTheOtherSide_BendsToTheOtherSide)
{
	WindTest test{};
	test.AddPole(glowing, in_the_view);
	test.scene.wind.direction = { -3.0f, 0.0f };

	const RenderedImage image = test.RenderWithWindSpeed(5.0f);

	EXPECT_LT(GetBrightColumn(image, GetHighestBrightRow(image)), middle_column - 3.0f);
}

TEST(Wind, WithoutADirection_MovesNothing)
{
	WindTest test{};
	test.AddPole(glowing, in_the_view);
	const RenderedImage without_wind = test.RenderWithWindSpeed(0.0f);
	test.scene.wind.direction = {};

	EXPECT_EQ(test.RenderWithWindSpeed(30.0f).pixels, without_wind.pixels);
}

TEST(Wind, Time_MovesTheTop)
{
	WindTest test{};
	test.AddPole(glowing, in_the_view);
	const RenderedImage image_before = test.RenderWithWindSpeed(5.0f);

	test.scene.wind.time = 1.0;
	const RenderedImage image = test.RenderWithWindSpeed(5.0f);

	const float column_before = GetBrightColumn(image_before, GetHighestBrightRow(image_before));
	EXPECT_GT(std::abs(GetBrightColumn(image, GetHighestBrightRow(image)) - column_before), 2.0f);
}

TEST(Wind, InAStorm_NeitherStretchesNorReachesTheGround)
{
	WindTest test{};
	test.AddPole(glowing, in_the_view);

	const RenderedImage image = test.RenderWithWindSpeed(1000.0f);

	const u32 highest_row = GetHighestBrightRow(image);
	const float height = static_cast<float>(foot_row - highest_row) / pixels_per_meter;
	const float shift = (GetBrightColumn(image, highest_row) - middle_column) / pixels_per_meter;
	EXPECT_GT(height, 0.3f);
	EXPECT_GT(shift, 0.5f);
	EXPECT_LT(std::hypot(height, shift), 1.0f);
}

TEST(Wind, OfAGlassPole_MovesItsTop)
{
	WindTest test{};
	l3d::Material glass = glowing;
	glass.transparency = l3d::Transparency::Glass;
	test.AddPole(glass, in_the_view);

	const RenderedImage image = test.RenderWithWindSpeed(5.0f);

	EXPECT_NEAR(GetBrightColumn(image, foot_row), middle_column, 0.5f);
	EXPECT_GT(GetBrightColumn(image, GetHighestBrightRow(image)), middle_column + 3.0f);
}

TEST(Wind, FromOutsideOfTheView_BendsIntoIt)
{
	WindTest test{};
	const lma::vec3 left_of_the_view{ -1.2f, -0.5f, -1.0f };
	test.AddPole(glowing, left_of_the_view);

	test.RenderWithWindSpeed(0.0f);
	const u32 count_without_wind = test.scene.CountDrawnInstances(test.ctx);
	const RenderedImage image = test.RenderWithWindSpeed(1000.0f);

	EXPECT_EQ(count_without_wind, 0u);
	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 1u);
	EXPECT_LT(GetHighestBrightRow(image), RenderedImage::size);
}

struct Shading
{
	std::string name{};
	bool is_from_a_lamp{};
	float alpha_cutoff{};

	friend void PrintTo(const Shading& shading, std::ostream* stream) { *stream << shading.name; }
};

class ShadowInTheWind : public testing::TestWithParam<Shading>
{
};

INSTANTIATE_TEST_SUITE_P(Wind, ShadowInTheWind, testing::Values(
	Shading{ .name = "SolidInSunlight" },
	Shading{ .name = "CutoutInSunlight", .alpha_cutoff = 0.5f },
	Shading{ .name = "SolidInLamplight", .is_from_a_lamp = true },
	Shading{ .name = "CutoutInLamplight", .is_from_a_lamp = true, .alpha_cutoff = 0.5f }),
	[](const testing::TestParamInfo<Shading>& test) { return test.param.name; });

TEST_P(ShadowInTheWind, FollowsThePole)
{
	/* The pole is behind the camera, and its shadow is on the wall in front of it */
	WindTest test{};
	const l3d::Transform wall{ .position = { 0.0f, 0.0f, -2.0f }, .scale = white * 4.0f };
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({ .roughness = 1.0f }), .transform = wall.ToMatrix() });
	const lma::vec3 behind_the_camera{ 0.0f, -0.5f, 0.5f };
	test.AddPole({ .alpha_cutoff = GetParam().alpha_cutoff, .double_sided = true, .sway = sway_of_a_pole }, behind_the_camera);
	if (GetParam().is_from_a_lamp)
	{
		test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, 3.0f }, .intensity = white * 50.0f, .range = 20.0f, .casts_shadows = true });
	}
	else
	{
		test.scene.lighting.sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = white * 2.0f, .shadow_distance = 10.0f };
	}

	const RenderedImage without_wind = test.RenderWithWindSpeed(0.0f);
	const RenderedImage image = test.RenderWithWindSpeed(10.0f);

	/* The lamp is half as far from the pole as from the wall, which makes the shadow twice as large */
	const float near_the_top = GetParam().is_from_a_lamp ? 0.4f : 0.2f;
	const int lit = without_wind.At(0.5f, near_the_top).r;
	EXPECT_LT(without_wind.At(0.0f, near_the_top).r, lit / 2);
	EXPECT_NEAR(image.At(0.0f, near_the_top).r, lit, 25);
	EXPECT_LT(image.At(0.0f, -near_the_top).r, lit / 2);
}

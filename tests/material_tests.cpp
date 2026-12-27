#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	constexpr Pixel white{ 255, 255, 255, 255 };
	constexpr Pixel red{ 255, 0, 0, 255 };
	constexpr Pixel green{ 0, 255, 0, 255 };
	constexpr Pixel blue{ 0, 0, 255, 255 };

	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Lighting only_sun{ .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = { 1.0f, 1.0f, 1.0f } }, .sky = l3d::Sky::Uniform({}) };
	const l3d::Lighting only_sun_from_the_top_right{ .sun = { .direction = { -1.0f, -0.6f, -1.0f }, .illuminance = { 2.0f, 2.0f, 2.0f } }, .sky = l3d::Sky::Uniform({}) };

	const l3d::Transform in_front_of_the_camera{ .position = { 0.0f, 0.0f, -2.0f } };
	const l3d::Transform turned_around{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(static_cast<float>(lma::pi)) };

	l3d::TextureHandle AddPlainTexture(l3d::Scene& scene, const Pixel& pixel, l3d::TextureContent content)
	{
		return scene.AddTexture(CreateImage(1, 1, { pixel }), content);
	}

	uint8_t ToUnorm8(float value)
	{
		return static_cast<uint8_t>(std::lround(255.0f * value));
	}

	/* As it is stored in a normal texture */
	Pixel ToPixel(const lma::vec3& direction)
	{
		return { ToUnorm8(0.5f + 0.5f * direction.x()), ToUnorm8(0.5f + 0.5f * direction.y()), ToUnorm8(0.5f + 0.5f * direction.z()), 255 };
	}

	struct SquareTest : SceneTest
	{
		/* A square with a material, which can use textures that are added first. It replaces the last square. */
		template <typename CreateMaterial>
		RenderedImage RenderSquare(const l3d::Lighting& lighting, const CreateMaterial& create_material, const Square& square = {}, const l3d::Transform& transform = in_front_of_the_camera)
		{
			if (instance != l3d::InstanceHandle{})
			{
				scene.RemoveInstance(instance);
			}
			scene.lighting = lighting;
			const l3d::MaterialHandle material = scene.AddMaterial(create_material(scene));
			instance = scene.AddInstance({ .mesh = AddSquare(scene, square), .material = material, .transform = transform.ToMatrix() });
			return Render();
		}

		l3d::InstanceHandle instance{};
	};
}

TEST(Material, BaseColorTexture_IsReadAsSrgbAndMultiplied)
{
	SquareTest test{};
	const RenderedImage textured = test.RenderSquare(only_sun, [](l3d::Scene& scene)
		{
			return l3d::Material{ .base_color = { 1.0f, 0.5f, 1.0f }, .base_color_texture = AddPlainTexture(scene, { 188, 188, 0, 255 }, l3d::TextureContent::Color) };
		});

	/* 188 is about half as bright as 255 */
	const RenderedImage expected = test.RenderSquare(only_sun, [](l3d::Scene&) { return l3d::Material{ .base_color = { 0.503f, 0.2515f, 0.0f } }; });
	ExpectNear(textured.Middle(), expected.Middle(), 1);
}

TEST(Material, TextureCoordinates_StartAtTheTopLeft)
{
	SquareTest test{};
	const RenderedImage image = test.RenderSquare(only_sun, [](l3d::Scene& scene)
		{
			return l3d::Material{ .base_color_texture = scene.AddTexture(CreateImage(2, 2, { red, green, blue, black }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp) };
		});

	const Pixel top_left = image.At(-0.4f, 0.4f);
	const Pixel top_right = image.At(0.4f, 0.4f);
	const Pixel bottom_left = image.At(-0.4f, -0.4f);
	EXPECT_GT(top_left.r, 2 * std::max(top_left.g, top_left.b));
	EXPECT_GT(top_right.g, 2 * std::max(top_right.r, top_right.b));
	EXPECT_GT(bottom_left.b, 2 * std::max(bottom_left.r, bottom_left.g));
}

TEST(Material, TextureWrap_DecidesWhatIsOutsideOfTheTexture)
{
	SquareTest test{};
	const auto render = [&test](l3d::TextureWrap wrap)
	{
		return test.RenderSquare(only_sun, [wrap](l3d::Scene& scene)
			{
				return l3d::Material{ .base_color_texture = scene.AddTexture(CreateImage(2, 1, { red, green }), l3d::TextureContent::Color, wrap) };
			}, { .texture_repeats = 2.0f });
	};

	/* A quarter into the second time that the texture fits */
	const Pixel repeated = render(l3d::TextureWrap::Repeat).At(0.125f, 0.0f);
	const Pixel clamped = render(l3d::TextureWrap::Clamp).At(0.125f, 0.0f);

	EXPECT_GT(repeated.r, 2 * repeated.g);
	EXPECT_GT(clamped.g, 2 * clamped.r);
}

TEST(Material, TextureWithDetailsSmallerThanAPixel_ShowsTheirAverage)
{
	SquareTest test{};
	constexpr u32 size = 256;
	std::vector<Pixel> checkerboard(size * size);
	for (u32 i = 0; i < size * size; i++)
	{
		const bool is_white = (i % size + i / size) % 2 == 0;
		checkerboard[i] = is_white ? white : black;
	}

	const RenderedImage textured = test.RenderSquare(only_sun, [&](l3d::Scene& scene)
		{
			return l3d::Material{ .base_color_texture = scene.AddTexture(CreateImage(size, size, checkerboard), l3d::TextureContent::Color) };
		}, { .texture_repeats = 3.0f });

	const RenderedImage expected = test.RenderSquare(only_sun, [](l3d::Scene&) { return l3d::Material{ .base_color = { 0.5f, 0.5f, 0.5f } }; });
	ExpectNear(textured.At(-0.31f, 0.17f), expected.At(-0.31f, 0.17f), 1);
	ExpectNear(textured.At(0.23f, -0.4f), expected.At(0.23f, -0.4f), 1);
}

TEST(Material, MetallicRoughnessTexture_HasRoughnessInGreenAndMetallicInBlue)
{
	SquareTest test{};
	const RenderedImage textured = test.RenderSquare(only_sun_from_the_top_right, [](l3d::Scene& scene)
		{
			const l3d::TextureHandle texture = AddPlainTexture(scene, { 255, 153, 51, 255 }, l3d::TextureContent::Values);
			return l3d::Material{ .base_color = { 0.9f, 0.5f, 0.1f }, .metallic = 1.0f, .roughness = 0.5f, .metallic_roughness_texture = texture };
		});

	const RenderedImage expected = test.RenderSquare(only_sun_from_the_top_right, [](l3d::Scene&)
		{
			return l3d::Material{ .base_color = { 0.9f, 0.5f, 0.1f }, .metallic = 0.2f, .roughness = 0.3f };
		});
	ExpectNear(textured.Middle(), expected.Middle(), 1);
	EXPECT_NE(textured.Middle(), black);
}

TEST(Material, NormalTexture_ActsLikeTheSameNormalInTheMesh)
{
	SquareTest test{};
	const lma::vec3 to_the_right = lma::vec3(0.7f, 0.0f, 1.0f).GetNormalized();
	const lma::vec3 up = lma::vec3(0.0f, 0.7f, 1.0f).GetNormalized();
	const lma::vec3 to_the_left_and_down = lma::vec3(-0.5f, -0.3f, 1.0f).GetNormalized();
	const l3d::Transform on_its_side{ .position = { 0.2f, 0.1f, -2.0f }, .rotation = lma::quat::RotationZ(1.2f) * lma::quat::RotationX(0.3f) };
	const std::array<l3d::Transform, 3> transforms = { in_front_of_the_camera, on_its_side, turned_around };

	for (const lma::vec3& normal : { to_the_right, up, to_the_left_and_down })
	{
		for (const l3d::Transform& transform : transforms)
		{
			SCOPED_TRACE(testing::Message() << "normal " << normal.x() << ' ' << normal.y() << ", facing the camera " << (&transform != &transforms[2]));
			/* The light comes from behind the camera, which sees the back of the square that is turned around */
			const RenderedImage textured = test.RenderSquare(only_sun_from_the_top_right, [&](l3d::Scene& scene)
				{
					return l3d::Material{ .normal_texture = AddPlainTexture(scene, ToPixel(normal), l3d::TextureContent::Values), .double_sided = true };
				}, {}, transform);

			const RenderedImage expected = test.RenderSquare(only_sun_from_the_top_right, [](l3d::Scene&) { return l3d::Material{ .double_sided = true }; }, { .normal = normal }, transform);

			ExpectNear(textured.Middle(), expected.Middle(), 2);
			EXPECT_NE(textured.Middle(), black);
		}
	}
}

TEST(Material, NormalScaleOfZero_LeavesTheNormalOfTheMesh)
{
	SquareTest test{};
	const RenderedImage textured = test.RenderSquare(only_sun_from_the_top_right, [](l3d::Scene& scene)
		{
			const l3d::TextureHandle texture = AddPlainTexture(scene, ToPixel({ 0.6f, 0.0f, 0.8f }), l3d::TextureContent::Values);
			return l3d::Material{ .normal_texture = texture, .normal_scale = 0.0f };
		});

	const RenderedImage expected = test.RenderSquare(only_sun_from_the_top_right, [](l3d::Scene&) { return l3d::Material{}; });
	ExpectNear(textured.Middle(), expected.Middle(), 1);
}

/* A ball of large triangles, which either share vertices with the normals of a real ball, or have their own */
static l3d::MeshHandle AddBall(l3d::Scene& scene, bool are_vertices_shared)
{
	constexpr u32 column_count = 7;
	constexpr u32 row_count = 5;
	std::vector<l3d::Vertex> vertices{};
	std::vector<u32> indices{};
	for (u32 row = 0; row <= row_count; row++)
	{
		const float down = static_cast<float>(lma::pi) * static_cast<float>(row) / row_count;
		for (u32 column = 0; column < column_count; column++)
		{
			const float around = 2.0f * static_cast<float>(lma::pi) * static_cast<float>(column) / column_count;
			const lma::vec3 position{ std::sin(down) * std::sin(around), std::cos(down), std::sin(down) * std::cos(around) };
			vertices.push_back({ .position = position, .normal = position, .texture_coordinates = { 0.3f * around, down } });

			const u32 next_column = (column + 1) % column_count;
			const std::array<u32, 4> corners = { row * column_count + column, (row + 1) * column_count + column, (row + 1) * column_count + next_column, row * column_count + next_column };
			if (row > 0 && row < row_count)
			{
				indices.insert(indices.end(), { corners[0], corners[1], corners[3] });
			}
			if (row < row_count - 1)
			{
				indices.insert(indices.end(), { corners[1], corners[2], row == 0 ? corners[0] : corners[3] });
			}
		}
	}
	if (are_vertices_shared)
	{
		return scene.AddMesh(vertices, indices);
	}

	std::vector<l3d::Vertex> own_vertices{};
	std::vector<u32> own_indices{};
	for (size_t i = 0; i < indices.size(); i += 3)
	{
		const lma::vec3 first = vertices[indices[i]].position;
		const lma::vec3 normal = lma::vec3::Cross(vertices[indices[i + 1]].position - first, vertices[indices[i + 2]].position - first).GetNormalized();
		for (size_t corner = 0; corner < 3; corner++)
		{
			own_indices.push_back(static_cast<u32>(own_vertices.size()));
			own_vertices.push_back(vertices[indices[i + corner]]);
			own_vertices.back().normal = normal;
		}
	}
	return scene.AddMesh(own_vertices, own_indices);
}

struct FlatMaterial
{
	const char* name{};
	l3d::Material material{};
	bool has_normal_texture{};
};

class FlatShading : public testing::TestWithParam<FlatMaterial>
{
};

INSTANTIATE_TEST_SUITE_P(, FlatShading, testing::Values(
	FlatMaterial{ "Opaque", {} },
	FlatMaterial{ "SeenFromTheInside", { .double_sided = true } },
	FlatMaterial{ "Transparent", { .transparency = l3d::Transparency::Fade, .opacity = 0.7f, .double_sided = true } },
	FlatMaterial{ "WithANormalTexture", {}, true }),
	[](const testing::TestParamInfo<FlatMaterial>& test) { return test.param.name; });

TEST_P(FlatShading, SharedVertices_LookLikeANormalForEachTriangle)
{
	SceneTest test{};
	test.scene.lighting = { .sun = { .direction = { -1.0f, -0.6f, -1.0f }, .illuminance = { 1.5f, 1.5f, 1.5f } }, .sky = { .zenith = { 0.4f, 0.0f, 0.0f }, .horizon = { 0.0f, 0.4f, 0.0f }, .ground = { 0.0f, 0.0f, 0.4f } } };
	l3d::Material material = GetParam().material;
	if (GetParam().has_normal_texture)
	{
		material.normal_texture = AddPlainTexture(test.scene, ToPixel(lma::vec3(0.4f, 0.2f, 1.0f).GetNormalized()), l3d::TextureContent::Values);
	}
	const l3d::MaterialHandle material_handle = test.scene.AddMaterial(material);

	/* The camera is inside of the ball if its back is to be seen */
	const bool is_inside = GetParam().material.double_sided && GetParam().material.transparency == l3d::Transparency::None;
	const l3d::Transform transform{ .position = { 0.1f, 0.0f, is_inside ? 0.2f : -2.0f }, .rotation = lma::quat::RotationX(0.4f), .scale = { 1.5f, 0.9f, 1.1f } };
	const auto render = [&](bool are_vertices_shared)
	{
		const l3d::InstanceHandle ball = test.scene.AddInstance({ .mesh = AddBall(test.scene, are_vertices_shared), .material = material_handle, .transform = transform.ToMatrix() });
		const RenderedImage image = test.Render();
		test.scene.RemoveInstance(ball);
		return image;
	};

	const RenderedImage expected = render(false);
	const RenderedImage smooth = render(true);
	material.flat_shading = true;
	test.scene.SetMaterial(material_handle, material);
	const RenderedImage flat = render(true);

	for (size_t i = 0; i < flat.pixels.size(); i++)
	{
		SCOPED_TRACE(testing::Message() << "column " << i % RenderedImage::size << ", row " << i / RenderedImage::size);
		ExpectNear(flat.pixels[i], expected.pixels[i], 2);
	}
	EXPECT_NE(smooth.pixels, expected.pixels);
}

TEST(Material, OcclusionTexture_DarkensTheSkylight)
{
	SquareTest test{};
	const RenderedImage image = test.RenderSquare({ .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.5f, 0.5f, 0.5f }) }, [](l3d::Scene& scene)
		{
			/* In red, and with the strength it lets half of the light through */
			return l3d::Material{ .occlusion_texture = AddPlainTexture(scene, { 95, 255, 255, 255 }, l3d::TextureContent::Values), .occlusion_strength = 0.8f };
		});

	/* A white surface reflects as much as the sky gives it */
	ExpectNear(image.Middle(), test.RenderSky({ 0.249f, 0.249f, 0.249f }), 1);
}

TEST(Material, OcclusionTexture_DoesNotAffectTheSun)
{
	SquareTest test{};
	const RenderedImage image = test.RenderSquare(only_sun, [](l3d::Scene& scene)
		{
			return l3d::Material{ .occlusion_texture = AddPlainTexture(scene, black, l3d::TextureContent::Values) };
		});

	const RenderedImage expected = test.RenderSquare(only_sun, [](l3d::Scene&) { return l3d::Material{}; });
	EXPECT_EQ(image.Middle(), expected.Middle());
}

TEST(Material, Emissive_IsAddedToTheReflectedLight)
{
	SquareTest test{};
	const l3d::Lighting lighting{ .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.0f, 0.2f, 0.0f }) };
	const RenderedImage image = test.RenderSquare(lighting, [](l3d::Scene& scene)
		{
			return l3d::Material{ .emissive = { 0.8f, 0.0f, 0.8f }, .emissive_texture = AddPlainTexture(scene, { 188, 255, 0, 255 }, l3d::TextureContent::Color) };
		});

	ExpectNear(image.Middle(), test.RenderSky({ 0.402f, 0.2f, 0.0f }), 1);
}

TEST(Material, AlphaCutoff_ShowsWhatIsBehindTheTransparentParts)
{
	const auto render = [](float alpha_cutoff)
	{
		SceneTest test{};
		test.scene.lighting = only_sun;
		const l3d::MeshHandle square = AddSquare(test.scene);
		const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(2, 1, { { 0, 255, 0, 0 }, green }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
		const l3d::MaterialHandle leaf = test.scene.AddMaterial({ .base_color_texture = texture, .alpha_cutoff = alpha_cutoff });
		const l3d::MaterialHandle wall = test.scene.AddMaterial({ .base_color = { 1.0f, 0.0f, 0.0f } });
		test.scene.AddInstance({ .mesh = square, .material = leaf, .transform = in_front_of_the_camera.ToMatrix() });
		const l3d::Transform behind{ .position = { 0.0f, 0.0f, -3.0f }, .scale = { 3.0f, 3.0f, 1.0f } };
		test.scene.AddInstance({ .mesh = square, .material = wall, .transform = behind.ToMatrix() });
		return test.Render();
	};

	const RenderedImage cutout = render(0.5f);
	const RenderedImage opaque = render(0.0f);

	EXPECT_GT(cutout.At(-0.4f, 0.0f).r, 2 * cutout.At(-0.4f, 0.0f).g);
	EXPECT_GT(cutout.At(0.4f, 0.0f).g, 2 * cutout.At(0.4f, 0.0f).r);
	EXPECT_GT(opaque.At(-0.4f, 0.0f).g, 2 * opaque.At(-0.4f, 0.0f).r);
}

TEST(Material, DoubleSided_LooksTheSameFromBehind)
{
	SquareTest test{};
	const auto create_material = [](l3d::Scene&) { return l3d::Material{ .double_sided = true }; };

	const RenderedImage front = test.RenderSquare(only_sun, create_material);
	const RenderedImage back = test.RenderSquare(only_sun, create_material, {}, turned_around);

	EXPECT_NE(front.Middle(), black);
	ExpectNear(back.Middle(), front.Middle(), 1);
}

TEST(Material, SetMaterial_CanMakeItDoubleSided)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const l3d::MaterialHandle material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = turned_around.ToMatrix() });
	const Pixel before = test.Render().Middle();

	test.scene.SetMaterial(material, { .double_sided = true });
	const Pixel after = test.Render().Middle();

	EXPECT_EQ(before, black);
	EXPECT_NE(after, black);
}

TEST(Material, SetMaterial_ReplacesTheTexture_WhichCanThenBeRemoved)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const l3d::TextureHandle red_texture = AddPlainTexture(test.scene, red, l3d::TextureContent::Color);
	const l3d::MaterialHandle material = test.scene.AddMaterial({ .base_color_texture = red_texture });
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = in_front_of_the_camera.ToMatrix() });
	const Pixel before = test.Render().Middle();

	const l3d::TextureHandle green_texture = AddPlainTexture(test.scene, green, l3d::TextureContent::Color);
	test.scene.SetMaterial(material, { .base_color_texture = green_texture });
	test.scene.RemoveTexture(red_texture);
	const Pixel after = test.Render().Middle();

	EXPECT_GT(before.r, 2 * before.g);
	EXPECT_GT(after.g, 2 * after.r);
	EXPECT_FALSE(test.scene.Contains(red_texture));
	EXPECT_TRUE(test.scene.Contains(green_texture));
}

TEST(Material, RemoveTexture_BeforeItWasUploaded_DoesNotAffectTheNextOne)
{
	SquareTest test{};
	const RenderedImage image = test.RenderSquare(only_sun, [](l3d::Scene& scene)
		{
			scene.RemoveTexture(AddPlainTexture(scene, red, l3d::TextureContent::Color));
			return l3d::Material{ .base_color_texture = AddPlainTexture(scene, green, l3d::TextureContent::Color) };
		});

	EXPECT_GT(image.Middle().g, 2 * image.Middle().r);
}

TEST(MaterialDeathTest, RemoveTexture_ThatAMaterialUses_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::TextureHandle texture = AddPlainTexture(test.scene, red, l3d::TextureContent::Color);
	const l3d::MaterialHandle material = test.scene.AddMaterial({ .base_color_texture = texture, .emissive_texture = texture });

	EXPECT_DEATH(test.scene.RemoveTexture(texture), "The texture can not be removed, it is still used by 1 materials");

	test.scene.RemoveMaterial(material);
	test.scene.RemoveTexture(texture);
	EXPECT_FALSE(test.scene.Contains(texture));
}

TEST(MaterialDeathTest, AddMaterial_WithARemovedTexture_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::TextureHandle texture = AddPlainTexture(test.scene, red, l3d::TextureContent::Color);
	test.scene.RemoveTexture(texture);

	EXPECT_DEATH(test.scene.AddMaterial({ .normal_texture = texture }), "The texture is not in the scene");
}

TEST(MaterialDeathTest, AddTexture_WithAnEmptyImage_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.AddTexture(lgx::Image{}, l3d::TextureContent::Color), "The image of a texture is empty");
}

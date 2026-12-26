#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <array>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
	constexpr float half_turn = static_cast<float>(lma::pi);
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Lighting no_light{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };

	/* What only gives off light has the same color from everywhere, and reflects nothing without other light */
	l3d::Material Glowing(const lma::vec3& color)
	{
		return { .base_color = {}, .emissive = color };
	}

	l3d::Material FadedGlow(const lma::vec3& color, float opacity)
	{
		l3d::Material material = Glowing(color);
		material.transparency = l3d::Transparency::Fade;
		material.opacity = opacity;
		return material;
	}

	struct TransparencyTest : SceneTest
	{
		explicit TransparencyTest(const l3d::Lighting& lighting = no_light) { scene.lighting = lighting; }

		l3d::InstanceHandle Add(l3d::MeshHandle mesh, const l3d::Material& material, const l3d::Transform& transform)
		{
			return scene.AddInstance({ .mesh = mesh, .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}

		l3d::InstanceHandle AddSquareAt(float z, const l3d::Material& material) { return Add(square, material, { .position = { 0.0f, 0.0f, z } }); }

		l3d::MeshHandle square{ AddSquare(scene) };
	};
}

TEST(Transparency, Fade_MixesTheSurfaceWithWhatIsBehindIt)
{
	TransparencyTest test{};
	test.AddSquareAt(-2.0f, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.25f));
	test.AddSquareAt(-3.0f, Glowing({ 0.0f, 0.4f, 0.0f }));

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.2f, 0.3f, 0.0f }), 1);
}

TEST(Transparency, InFrontOfTheSky_ShowsItThroughTheSurface)
{
	TransparencyTest test{ { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({ 0.0f, 0.0f, 0.4f }) } };
	test.AddSquareAt(-2.0f, { .transparency = l3d::Transparency::Fade, .opacity = 0.0f });

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.0f, 0.0f, 0.4f }), 0);
}

TEST(Transparency, BehindSomethingElse_IsHidden)
{
	TransparencyTest test{};
	test.AddSquareAt(-2.0f, Glowing({ 0.0f, 0.4f, 0.0f }));
	test.AddSquareAt(-3.0f, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f));

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.0f, 0.4f, 0.0f }), 0);
}

struct SurfaceInTheLight
{
	std::string name{};
	l3d::Material material{};

	friend void PrintTo(const SurfaceInTheLight& surface, std::ostream* stream) { *stream << surface.name; }
};

class SurfaceWithTransparency : public testing::TestWithParam<SurfaceInTheLight>
{
};

TEST_P(SurfaceWithTransparency, WithFullOpacity_LooksLikeOneWithout)
{
	/* A shadow falls on a part of the squares, which show their front on the left and their back on the right. Everything is away
	   from the origin, where mixed up positions would not matter. */
	const lma::vec3 middle{ 5.0f, 1.0f, 3.0f };
	l3d::Sky sky{};
	sky.occlusion_distance = 0.0f;
	TransparencyTest test{ { .sun = { .direction = { 0.3f, -0.6f, -1.0f }, .illuminance = white * 1.5f }, .sky = sky } };
	test.camera.position = middle;
	test.scene.AddLight(l3d::PointLight{ .position = middle + lma::vec3{ 0.6f, 0.4f, -1.2f }, .intensity = { 0.5f, 0.2f, 0.1f }, .range = 3.0f });
	test.scene.AddLight(l3d::SpotLight{ .position = middle + lma::vec3{ -0.5f, 0.5f, -1.0f }, .direction = { 0.0f, -0.4f, -1.0f }, .intensity = { 0.1f, 0.2f, 0.5f } });
	test.Add(test.square, {}, { .position = middle + lma::vec3{ -0.3f, 0.9f, -0.5f }, .scale = white * 0.3f });
	const lgx::Image pattern = CreateImage(2, 2, { { 255, 255, 255, 255 }, { 200, 120, 60, 255 }, { 60, 200, 120, 255 }, { 120, 60, 200, 255 } });
	l3d::Material material = GetParam().material;
	material.base_color_texture = test.scene.AddTexture(pattern, l3d::TextureContent::Color);
	material.normal_texture = test.scene.AddTexture(CreateImage(1, 1, { { 150, 110, 240, 255 } }), l3d::TextureContent::Values);
	material.occlusion_texture = test.scene.AddTexture(CreateImage(1, 1, { { 100, 0, 0, 255 } }), l3d::TextureContent::Values);
	material.double_sided = true;
	material.emissive = { 0.02f, 0.01f, 0.03f };
	const l3d::MaterialHandle handle = test.scene.AddMaterial(material);
	const l3d::Transform front{ .position = middle + lma::vec3{ -0.9f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(0.4f) };
	const l3d::Transform back{ .position = middle + lma::vec3{ 1.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(half_turn - 0.4f) };
	test.scene.AddInstances(std::array{
		l3d::Instance{ .mesh = test.square, .material = handle, .transform = front.ToMatrix() },
		l3d::Instance{ .mesh = test.square, .material = handle, .transform = back.ToMatrix() },
	});
	const RenderedImage expected = test.Render();

	for (const l3d::Transparency transparency : { l3d::Transparency::Fade, l3d::Transparency::Glass })
	{
		material.transparency = transparency;
		test.scene.SetMaterial(handle, material);
		const RenderedImage image = test.Render();

		/* The other way through the renderer rounds the colors and directions */
		constexpr int tolerance = 2;
		for (size_t i = 0; i < image.pixels.size(); i++)
		{
			ExpectNear(image.pixels[i], expected.pixels[i], tolerance);
		}
	}
}

INSTANTIATE_TEST_SUITE_P(Transparency, SurfaceWithTransparency, testing::Values(
	SurfaceInTheLight{ "Matte", { .roughness = 0.9f } },
	SurfaceInTheLight{ "Glossy", { .roughness = 0.3f } },
	SurfaceInTheLight{ "Metal", { .metallic = 1.0f, .roughness = 0.4f } }), [](const testing::TestParamInfo<SurfaceInTheLight>& test) { return test.param.name; });

TEST(Transparency, WhiteGlass_InUniformSurroundings_CanNotBeSeen)
{
	/* It has to let through exactly the light that it does not reflect */
	TransparencyTest test{ { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(white * 0.5f) } };
	const l3d::MaterialHandle glass = test.scene.AddMaterial({});
	const l3d::Transform tilted{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(1.2f), .scale = white * 1.5f };
	test.scene.AddInstance({ .mesh = test.square, .material = glass, .transform = tilted.ToMatrix() });
	const Pixel sky = test.RenderSky(white * 0.5f);

	for (const float roughness : { 0.05f, 0.9f })
	{
		for (const float opacity : { 0.0f, 0.5f, 1.0f })
		{
			test.scene.SetMaterial(glass, { .roughness = roughness, .transparency = l3d::Transparency::Glass, .opacity = opacity });

			ExpectNear(test.Render().Middle(), sky, 1);
		}
	}
}

TEST(Transparency, Glass_LetsThroughWhatIsBehindItAndNotReflected)
{
	TransparencyTest test{};
	test.AddSquareAt(-3.0f, Glowing({ 0.0f, 0.5f, 0.0f }));
	const l3d::MaterialHandle glass = test.scene.AddMaterial({ .roughness = 0.0f, .transparency = l3d::Transparency::Glass, .opacity = 0.0f });
	test.scene.AddInstance({ .mesh = test.square, .material = glass, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const Pixel clear = test.Render().Middle();

	test.scene.SetMaterial(glass, { .roughness = 0.0f, .transparency = l3d::Transparency::Glass, .opacity = 0.5f });
	const Pixel half_covered = test.Render().Middle();

	/* A surface that is not metallic reflects 4% of the light that comes straight at it */
	ExpectNear(clear, test.RenderSky({ 0.0f, 0.96f * 0.5f, 0.0f }), 1);
	ExpectNear(half_covered, test.RenderSky({ 0.0f, 0.96f * 0.25f, 0.0f }), 1);
}

TEST(Transparency, ReflectionOfTheSun_StaysAsStrongInGlass_AndFadesOtherwise)
{
	TransparencyTest test{ { .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) } };
	const l3d::MaterialHandle material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = test.square, .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const auto render = [&](l3d::Transparency transparency, float opacity)
	{
		test.scene.SetMaterial(material, { .base_color = {}, .roughness = 0.4f, .transparency = transparency, .opacity = opacity });
		return test.Render().Middle();
	};

	const Pixel opaque = render(l3d::Transparency::None, 1.0f);
	const Pixel clear_glass = render(l3d::Transparency::Glass, 0.0f);
	const Pixel faded = render(l3d::Transparency::Fade, 0.0f);

	EXPECT_GT(opaque.r, 100);
	ExpectNear(clear_glass, opaque, 1);
	EXPECT_EQ(faded, (Pixel{ 0, 0, 0, 255 }));
}

TEST(Transparency, Opacity_IsMultipliedWithTheAlphaOfTheTexture)
{
	TransparencyTest test{};
	l3d::Material material = FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f);
	material.base_color_texture = test.scene.AddTexture(CreateImage(2, 1, { { 0, 0, 0, 255 }, { 0, 0, 0, 51 } }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
	test.AddSquareAt(-2.0f, material);

	const RenderedImage image = test.Render();

	ExpectNear(image.At(-0.4f, 0.0f), test.RenderSky({ 0.4f, 0.0f, 0.0f }), 1);
	ExpectNear(image.At(0.4f, 0.0f), test.RenderSky({ 0.08f, 0.0f, 0.0f }), 1);
}

TEST(Transparency, WithAnAlphaCutoff_StillLeavesOutTheParts)
{
	TransparencyTest test{};
	l3d::Material material = FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f);
	material.base_color_texture = test.scene.AddTexture(CreateImage(2, 1, { { 0, 0, 0, 255 }, { 0, 0, 0, 51 } }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
	material.alpha_cutoff = 0.5f;
	test.AddSquareAt(-2.0f, material);

	const RenderedImage image = test.Render();

	ExpectNear(image.At(-0.4f, 0.0f), test.RenderSky({ 0.4f, 0.0f, 0.0f }), 1);
	EXPECT_EQ(image.At(0.4f, 0.0f), (Pixel{ 0, 0, 0, 255 }));
}

TEST(Transparency, SeveralBehindEachOther_AreDrawnFromBackToFront_ForEachCamera)
{
	/* Added in the order from near to far for one camera, and from far to near for the other */
	TransparencyTest test{};
	for (const auto& [z, color] : { std::pair{ -2.0f, lma::vec3{ 0.8f, 0.0f, 0.0f } }, { -3.0f, { 0.0f, 0.8f, 0.0f } }, { -4.0f, { 0.0f, 0.0f, 0.8f } } })
	{
		l3d::Material material = FadedGlow(color, 0.5f);
		material.double_sided = true;
		test.AddSquareAt(z, material);
	}
	const l3d::Camera from_behind{ .position = { 0.0f, 0.0f, -6.0f }, .rotation = lma::quat::RotationY(half_turn), .vertical_field_of_view = lma::Angle::FromDegrees(90.0f) };
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::RenderTarget target_from_behind(test.ctx, RenderedImage::size, RenderedImage::size);

	/* In the same command buffer, where the second order must not replace the first */
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	test.renderer.Render(cmd_buf, test.scene, from_behind, target_from_behind.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	cmd_buf.Barrier(target_from_behind, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	ExpectNear(DownloadImage(test.ctx, target).Middle(), test.RenderSky({ 0.4f, 0.2f, 0.1f }), 1);
	ExpectNear(DownloadImage(test.ctx, target_from_behind).Middle(), test.RenderSky({ 0.1f, 0.2f, 0.4f }), 1);
}

TEST(Transparency, SetTransform_ChangesTheOrder)
{
	TransparencyTest test{};
	const l3d::InstanceHandle red = test.AddSquareAt(-2.0f, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f));
	test.AddSquareAt(-3.0f, FadedGlow({ 0.0f, 0.8f, 0.0f }, 0.5f));
	const Pixel before = test.Render().Middle();

	test.scene.SetTransform(red, l3d::Transform{ .position = { 0.0f, 0.0f, -4.0f } }.ToMatrix());
	const Pixel after = test.Render().Middle();

	ExpectNear(before, test.RenderSky({ 0.4f, 0.2f, 0.0f }), 1);
	ExpectNear(after, test.RenderSky({ 0.2f, 0.4f, 0.0f }), 1);
}

TEST(Transparency, OfMeshesAwayFromTheirOrigin_IsSortedByTheirMiddle)
{
	/* Their transforms are the other way around */
	const auto add_square_mesh = [](l3d::Scene& scene, float z)
	{
		const std::array<l3d::Vertex, 4> vertices = { { { { -1.0f, -1.0f, z } }, { { 1.0f, -1.0f, z } }, { { 1.0f, 1.0f, z } }, { { -1.0f, 1.0f, z } } } };
		return scene.AddMesh(vertices, std::array<u32, 6>{ 0, 1, 2, 0, 2, 3 });
	};
	TransparencyTest test{};
	test.Add(add_square_mesh(test.scene, 3.0f), FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f), { .position = { 0.0f, 0.0f, -5.0f } });
	test.Add(add_square_mesh(test.scene, 0.0f), FadedGlow({ 0.0f, 0.8f, 0.0f }, 0.5f), { .position = { 0.0f, 0.0f, -3.0f } });

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.4f, 0.2f, 0.0f }), 1);
}

TEST(Transparency, DoubleSided_ShowsTheBackThroughTheFront)
{
	/* Two sides of a box that both face outwards, where the near one comes first in the mesh and has the left of the texture */
	const lma::vec3 normal{ 0.0f, 0.0f, 1.0f };
	std::vector<l3d::Vertex> vertices{};
	for (const float z : { 0.5f, -0.5f })
	{
		const lma::vec2 texture_coordinates{ z > 0.0f ? 0.0f : 1.0f, 0.5f };
		for (const auto& [x, y] : { std::pair{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } })
		{
			vertices.push_back({ { x, y, z }, z > 0.0f ? normal : -normal, texture_coordinates });
		}
	}
	const std::array<u32, 12> indices = { 0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6 };
	TransparencyTest test{};
	const l3d::MeshHandle box = test.scene.AddMesh(vertices, indices);
	l3d::Material material = FadedGlow({ 0.8f, 0.8f, 0.0f }, 0.5f);
	material.emissive_texture = test.scene.AddTexture(CreateImage(2, 1, { { 255, 0, 0, 255 }, { 0, 255, 0, 255 } }), l3d::TextureContent::Color, l3d::TextureWrap::Clamp);
	const l3d::MaterialHandle handle = test.scene.AddMaterial(material);
	test.scene.AddInstance({ .mesh = box, .material = handle, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const Pixel single_sided = test.Render().Middle();

	material.double_sided = true;
	test.scene.SetMaterial(handle, material);
	const Pixel double_sided = test.Render().Middle();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 1u);
	ExpectNear(single_sided, test.RenderSky({ 0.4f, 0.0f, 0.0f }), 1);
	ExpectNear(double_sided, test.RenderSky({ 0.4f, 0.2f, 0.0f }), 1);
}

TEST(Transparency, SetMaterial_CanTurnItOnAndOffAgain)
{
	TransparencyTest test{};
	const l3d::MaterialHandle material = test.scene.AddMaterial(Glowing({ 0.8f, 0.0f, 0.0f }));
	test.scene.AddInstance({ .mesh = test.square, .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const Pixel before = test.Render().Middle();

	test.scene.SetMaterial(material, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f));
	const Pixel transparent = test.Render().Middle();
	test.scene.SetMaterial(material, Glowing({ 0.8f, 0.0f, 0.0f }));
	const Pixel after = test.Render().Middle();

	ExpectNear(transparent, test.RenderSky({ 0.4f, 0.0f, 0.0f }), 1);
	EXPECT_EQ(after, before);
}

TEST(Transparency, RemoveInstance_LeavesTheOthers)
{
	TransparencyTest test{};
	const l3d::InstanceHandle red = test.AddSquareAt(-2.0f, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f));
	const l3d::InstanceHandle green = test.AddSquareAt(-3.0f, FadedGlow({ 0.0f, 0.8f, 0.0f }, 0.5f));
	test.Render();

	test.scene.RemoveInstance(red);
	const Pixel without_red = test.Render().Middle();
	test.scene.RemoveInstance(green);
	const Pixel without_any = test.Render().Middle();

	ExpectNear(without_red, test.RenderSky({ 0.0f, 0.4f, 0.0f }), 1);
	EXPECT_EQ(without_any, (Pixel{ 0, 0, 0, 255 }));
}

TEST(Transparency, OutsideOfTheView_IsNotDrawn)
{
	TransparencyTest test{};
	test.AddSquareAt(-2.0f, FadedGlow(white, 0.5f));
	test.AddSquareAt(2.0f, FadedGlow(white, 0.5f));
	test.AddSquareAt(-3.0f, Glowing(white));

	test.Render();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 2u);
}

TEST(Transparency, OfASkinnedInstance_FollowsThePose)
{
	/* Nothing in the scene is opaque */
	TransparencyTest test{};
	const l3d::InstanceHandle instance = test.Add(AddSquare(test.scene, { .has_joint = true }), FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f), { .position = { 0.0f, 0.0f, -2.0f } });
	test.AddSquareAt(-3.0f, FadedGlow({ 0.0f, 0.8f, 0.0f }, 0.5f));
	const Pixel before = test.Render().Middle();

	test.scene.SetPose(instance, std::array{ l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const Pixel after = test.Render().Middle();

	ExpectNear(before, test.RenderSky({ 0.4f, 0.2f, 0.0f }), 1);
	ExpectNear(after, test.RenderSky({ 0.2f, 0.4f, 0.0f }), 1);
}

TEST(Transparency, OfMoreThanFitInTheFirstBuffers_DrawsEach)
{
	constexpr int row_count = 40;
	constexpr int column_count = 40;
	TransparencyTest test{};
	const l3d::MaterialHandle material = test.scene.AddMaterial(FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.5f));
	for (int i = 0; i < row_count * column_count; i++)
	{
		const float x = (static_cast<float>(i % column_count) + 0.5f) / (0.5f * column_count) - 1.0f;
		const float y = (static_cast<float>(i / column_count) + 0.5f) / (0.5f * row_count) - 1.0f;
		const l3d::Transform transform{ .position = { x, y, -1.0f }, .scale = white * (1.0f / column_count) };
		test.scene.AddInstance({ .mesh = test.square, .material = material, .transform = transform.ToMatrix() });
	}

	const RenderedImage image = test.Render();

	const Pixel expected = test.RenderSky({ 0.4f, 0.0f, 0.0f });
	for (const Pixel& pixel : image.pixels)
	{
		ExpectNear(pixel, expected, 1);
	}
}

TEST(Transparency, InFrontOfMoreLightThanATextureHolds_HidesItWithFullOpacity)
{
	TransparencyTest test{ { .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = white * 1e5f }, .sky = l3d::Sky::Uniform({}) } };
	test.AddSquareAt(-3.0f, { .metallic = 1.0f, .roughness = 0.0f });

	/* The normal is away from the sun, so that it reflects nothing */
	test.Add(AddSquare(test.scene, { .normal = { 0.0f, 0.0f, -1.0f } }), FadedGlow({ 0.4f, 0.0f, 0.0f }, 1.0f), { .position = { 0.0f, 0.0f, -2.0f } });

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.4f, 0.0f, 0.0f }), 1);
}

TEST(Transparency, CastsNoShadow)
{
	/* The square is above the view, and its shadow would be in the middle of it */
	TransparencyTest test{ { .sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) } };
	test.Add(test.square, {}, { .position = { 0.0f, 0.0f, -4.0f }, .scale = white * 8.0f });
	const Pixel without_square = test.Render().Middle();
	const l3d::MaterialHandle material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = test.square, .material = material, .transform = l3d::Transform{ .position = { 0.0f, 2.5f, -1.5f } }.ToMatrix() });
	const Pixel behind_opaque = test.Render().Middle();

	test.scene.SetMaterial(material, { .transparency = l3d::Transparency::Fade });
	const Pixel behind_transparent = test.Render().Middle();

	EXPECT_LT(behind_opaque.r, without_square.r / 2);
	EXPECT_EQ(behind_transparent, without_square);
}

TEST(Transparency, WithTemporalAntialiasing_LooksTheSameInAStillImage)
{
	TransparencyTest test{};
	test.AddSquareAt(-2.0f, FadedGlow({ 0.8f, 0.0f, 0.0f }, 0.25f));
	test.AddSquareAt(-3.0f, Glowing({ 0.0f, 0.4f, 0.0f }));
	const Pixel expected = test.Render().Middle();

	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	test.Render();
	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, expected, 1);
}

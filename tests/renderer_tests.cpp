#include <gtest/gtest.h>
#include "SceneRendering.h"
#include "VectorComparison.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);

	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Sun sun_from_behind_the_camera{ .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = white };

	l3d::InstanceHandle AddSquareWith(l3d::Scene& scene, const l3d::Material& material, const l3d::Transform& transform)
	{
		return scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
	}
}

TEST(Renderer, Render_EmptyScene_ShowsTheSky)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.54f, 0.04f, 0.04f }) };

	const RenderedImage image = test.Render();

	/* The tone mapper takes 0.03 from dark colors like this one, and 0.51 and 0.01 are 189 and 25 in sRGB */
	ExpectNear(image.Middle(), { 189, 25, 25, 255 }, 1);
	EXPECT_EQ(image.pixels, std::vector<Pixel>(image.pixels.size(), image.Middle()));
}

TEST(Renderer, Render_ToAnSrgbTarget_StoresTheSameColors)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.5f, 0.2f, 0.1f }) };
	const RenderedImage expected = test.Render();
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8Srgb);
	l3d::Renderer renderer(test.ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8Srgb);

	lgx::CommandBuffer cmd_buf(test.ctx);
	renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	ExpectNear(DownloadImage(test.ctx, target).Middle(), expected.Middle(), 1);
}

/* The other tests create them when they are first used */
TEST(Renderer, Render_WithPipelinesCreatedAtOnce_LooksTheSame)
{
	SceneTest test{};
	const auto add_objects = [](l3d::Scene& scene)
	{
		scene.lighting = { .sun = sun_from_behind_the_camera, .sky = l3d::Sky::Uniform({ 0.5f, 0.2f, 0.1f }) };
		scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white });
		AddSquareWith(scene, { .base_color = { 0.8f, 0.1f, 0.1f } }, { .position = { -1.0f, 0.0f, -4.0f } });
		AddSquareWith(scene, { .emissive = white * 5.0f, .alpha_cutoff = 0.5f, .double_sided = true }, { .position = { 1.0f, 0.0f, -4.0f } });
	};
	test.camera.bloom = 0.05f;
	add_objects(test.scene);
	l3d::Scene scene(test.ctx);
	add_objects(scene);
	l3d::Renderer renderer(test.ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8);

	const RenderedImage image = RenderImage(test.ctx, renderer, scene, test.camera);

	EXPECT_EQ(image.pixels, test.Render().pixels);
}

TEST(Renderer, Render_ShowsRightAndUpWhereTheyAre)
{
	SceneTest test{};
	test.scene.lighting = { .sun = sun_from_behind_the_camera, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, { .base_color = { 1.0f, 0.0f, 0.0f } }, { .position = { 2.0f, 0.0f, -4.0f } });
	AddSquareWith(test.scene, { .base_color = { 0.0f, 1.0f, 0.0f } }, { .position = { 0.0f, 2.0f, -4.0f } });

	const RenderedImage image = test.Render();

	EXPECT_GT(image.At(0.5f, 0.0f).r, image.At(0.5f, 0.0f).g);
	EXPECT_GT(image.At(0.0f, 0.5f).g, image.At(0.0f, 0.5f).r);
	EXPECT_EQ(image.At(-0.5f, 0.0f), black);
	EXPECT_EQ(image.At(0.0f, -0.5f), black);
}

TEST(Renderer, Render_FromAMovedAndRotatedCamera_LooksTheSame)
{
	const auto render_with = [](const lma::vec3& position, const lma::quat& rotation)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.5f, 0.5f, 0.5f }) };
		test.camera.position = position;
		test.camera.rotation = rotation;
		const lma::vec3 in_front = TransformPosition(rotation.ToMat4(), { 0.5f, 0.25f, -3.0f });
		AddSquareWith(test.scene, { .base_color = { 0.8f, 0.1f, 0.1f } }, { .position = position + in_front, .rotation = rotation });
		return test.Render();
	};

	const RenderedImage image = render_with({}, {});
	const RenderedImage rotated_image = render_with({ 30.0f, 4.0f, -7.0f }, lma::quat::RotationY(2.0f) * lma::quat::RotationX(0.5f));

	EXPECT_NE(image.At(0.17f, 0.08f), image.At(-0.8f, -0.8f));
	ExpectNear(rotated_image.At(0.17f, 0.08f), image.At(0.17f, 0.08f), 2);
	ExpectNear(rotated_image.At(-0.8f, -0.8f), image.At(-0.8f, -0.8f), 2);
}

TEST(Renderer, Render_NearerObjects_HideThoseBehind_WhateverTheOrder)
{
	SceneTest test{};
	test.scene.lighting = { .sun = sun_from_behind_the_camera, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, { .base_color = { 0.0f, 0.0f, 1.0f } }, { .position = { 0.0f, 0.0f, -3.0f } });
	AddSquareWith(test.scene, { .base_color = { 1.0f, 0.0f, 0.0f } }, { .position = { 0.0f, 0.0f, -2.0f } });
	AddSquareWith(test.scene, { .base_color = { 0.0f, 1.0f, 0.0f } }, { .position = { 0.0f, 0.0f, -4.0f } });

	const Pixel pixel = test.Render().Middle();

	EXPECT_GT(pixel.r, pixel.g);
	EXPECT_GT(pixel.r, pixel.b);
}

TEST(Renderer, Render_FromBehind_DoesNotShowTheTriangles)
{
	SceneTest test{};
	test.scene.lighting = { .sun = { .direction = { 0.0f, 0.0f, 1.0f }, .illuminance = white }, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, {}, { .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(2.0f * quarter_turn) });

	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(Renderer, Render_SurfaceThatFacesTheCamera_IsNotTakenForSky)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(white) };
	AddSquareWith(test.scene, { .base_color = {} }, { .position = { 0.0f, 0.0f, -2.0f } });

	const RenderedImage image = test.Render();

	EXPECT_LT(image.Middle().r, image.At(0.9f, 0.9f).r / 2);
}

TEST(Renderer, Render_WhiteSurfaces_AreAsBrightAsAUniformSky)
{
	SceneTest test{};
	test.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.5f, 0.5f, 0.5f }) };
	const l3d::MaterialHandle material = test.scene.AddMaterial({});
	const l3d::Transform tilted{ .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationY(0.8f) };
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = tilted.ToMatrix() });
	for (const float metallic : { 0.0f, 1.0f })
	{
		for (const float roughness : { 0.0f, 0.5f, 1.0f })
		{
			test.scene.SetMaterial(material, { .metallic = metallic, .roughness = roughness });

			const RenderedImage image = test.Render();

			SCOPED_TRACE(testing::Message() << "metallic " << metallic << ", roughness " << roughness);
			ExpectNear(image.Middle(), image.At(0.95f, 0.95f), 1);
		}
	}
}

TEST(Renderer, Render_SunBehindTheSurface_DoesNotLightIt)
{
	SceneTest test{};
	test.scene.lighting = { .sun = { .direction = { 0.0f, 0.0f, 1.0f }, .illuminance = white }, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, {}, { .position = { 0.0f, 0.0f, -2.0f } });

	EXPECT_EQ(test.Render().Middle(), black);
}

/* The reflection of the sun gets larger and less bright with the square of the roughness, which is the alpha of the GGX
   distribution. That is 1 / (pi * alpha^2) at its middle, and (1 + alpha^2)^2 / 4 of that where the tangent of the angle to
   the half vector is alpha. */
TEST(Renderer, Render_RoughMetalInTheSun_HasAHighlightAsLargeAsGgx)
{
	const float pi = static_cast<float>(lma::pi);
	const float brightness = 0.5f;
	SceneTest test{};
	const l3d::MaterialHandle metal = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = metal, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	const auto render_with_sun_at = [&](float angle, float illuminance)
	{
		const l3d::Sun sun{ .direction = { -std::sin(angle), 0.0f, -std::cos(angle) }, .illuminance = white * illuminance, .shadow_distance = 0.0f };
		test.scene.lighting = { .sun = sun, .sky = l3d::Sky::Uniform({}) };
		return test.Render().Middle();
	};

	for (const float roughness : { 0.3f, 0.4f, 0.5f })
	{
		test.scene.SetMaterial(metal, { .metallic = 1.0f, .roughness = roughness });
		const float alpha = roughness * roughness;
		const float illuminance = 4.0f * pi * alpha * alpha * brightness;

		const Pixel at_the_middle = render_with_sun_at(0.0f, illuminance);
		const Pixel at_the_side = render_with_sun_at(2.0f * std::atan(alpha), illuminance);

		SCOPED_TRACE(testing::Message() << "roughness " << roughness);
		const float share_at_the_side = 0.25f * (1.0f + alpha * alpha) * (1.0f + alpha * alpha);
		ExpectNear(at_the_middle, test.RenderSky(white * brightness), 1);
		ExpectNear(at_the_side, test.RenderSky(white * (brightness * share_at_the_side)), 2);
	}
}

TEST(Renderer, Render_MatteSurfaceInTheSun_ReflectsItDividedByPi)
{
	const float pi = static_cast<float>(lma::pi);
	SceneTest test{};
	const float brightness = 0.5f;
	test.scene.lighting = { .sun = { .direction = { 0.0f, 0.0f, -7.0f }, .illuminance = white * (pi * brightness) }, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, { .roughness = 1.0f }, { .position = { 0.0f, 0.0f, -2.0f } });
	SceneTest reference{};
	reference.scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(white * brightness) };

	/* The reflection at the surface adds 0.04 * 0.25 for a rough surface seen from the front, and leaves 0.96 of the rest */
	const float reflected = 0.96f + 0.04f * 0.25f;
	reference.camera.exposure = reflected;

	ExpectNear(test.Render().Middle(), reference.Render().Middle(), 1);
}

TEST(Renderer, Render_StretchedInstance_KeepsNormalsPerpendicular)
{
	/* The same slanted surface, once from its vertices and once from stretching one with a slope of 1 */
	const auto render_slope = [](float mesh_height, float height_scale)
	{
		SceneTest test{};
		test.scene.lighting = { .sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform({}) };
		const lma::vec3 normal = lma::vec3(0.0f, 1.0f, mesh_height).GetNormalized();
		const std::array<l3d::Vertex, 4> vertices = { {
			{ { -1.0f, -mesh_height, 1.0f }, normal },
			{ { 1.0f, -mesh_height, 1.0f }, normal },
			{ { 1.0f, mesh_height, -1.0f }, normal },
			{ { -1.0f, mesh_height, -1.0f }, normal },
		} };
		const std::array<u32, 6> indices = { 0, 1, 2, 0, 2, 3 };
		const l3d::Transform transform{ .position = { 0.0f, 0.0f, -3.0f }, .scale = { 1.0f, height_scale, 1.0f } };
		test.scene.AddInstance({ .mesh = test.scene.AddMesh(vertices, indices), .material = test.scene.AddMaterial({ .roughness = 0.4f }), .transform = transform.ToMatrix() });
		return test.Render().Middle();
	};

	const Pixel stretched = render_slope(1.0f, 4.0f);

	EXPECT_NE(stretched, black);
	ExpectNear(stretched, render_slope(4.0f, 1.0f), 1);
}

TEST(Renderer, Render_ScenesAndCamerasInOneCommandBuffer_AreIndependent)
{
	SceneTest test{};
	test.scene.lighting = { .sun = sun_from_behind_the_camera, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, {}, { .position = { 0.0f, 0.0f, -2.0f } });
	l3d::Scene empty_scene(test.ctx, l3d::PipelineCreation::OnFirstUse);
	empty_scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform({ 0.0f, 0.0f, 1.0f }) };
	l3d::Camera camera_looking_away = test.camera;
	camera_looking_away.LookAt({ 0.0f, 0.0f, 1.0f });

	std::array<lgx::RenderTarget, 3> targets{};
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	empty_scene.UploadChanges(test.ctx, cmd_buf);
	for (lgx::RenderTarget& target : targets)
	{
		target = lgx::RenderTarget(test.ctx, RenderedImage::size, RenderedImage::size);
	}
	test.renderer.Render(cmd_buf, test.scene, test.camera, targets[0].DefaultView());
	test.renderer.Render(cmd_buf, test.scene, camera_looking_away, targets[1].DefaultView());
	test.renderer.Render(cmd_buf, empty_scene, test.camera, targets[2].DefaultView());
	for (lgx::RenderTarget& target : targets)
	{
		cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	}
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	const Pixel square = DownloadImage(test.ctx, targets[0]).Middle();
	const Pixel nothing = DownloadImage(test.ctx, targets[1]).Middle();
	const Pixel blue_sky = DownloadImage(test.ctx, targets[2]).Middle();
	EXPECT_GT(square.r, 0);
	EXPECT_EQ(nothing, black);
	EXPECT_GT(blue_sky.b, blue_sky.r);
}

TEST(Renderer, Resize_RendersWithTheOtherSize)
{
	SceneTest test{};
	test.scene.lighting = { .sun = sun_from_behind_the_camera, .sky = l3d::Sky::Uniform({}) };
	AddSquareWith(test.scene, {}, { .position = { 0.0f, 0.0f, -2.0f } });
	test.Render();

	test.renderer.Resize(test.ctx, 2 * RenderedImage::size, RenderedImage::size);
	lgx::RenderTarget target(test.ctx, 2 * RenderedImage::size, RenderedImage::size);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);
	std::vector<Pixel> pixels(target.Width() * target.Height());
	lgx::Download(test.ctx, target, pixels.data());

	/* The square is as wide as it is high, half of the height of the image */
	const auto first_pixel_of_middle_row = pixels.begin() + target.Width() * (target.Height() / 2);
	const auto lit_pixel_count = target.Width() - std::count(first_pixel_of_middle_row, first_pixel_of_middle_row + target.Width(), black);
	EXPECT_NEAR(static_cast<double>(lit_pixel_count), target.Height() / 2.0, 1.0);
}

static std::vector<std::string> get_timed_parts(SceneTest& test)
{
	lgx::RenderTarget target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	std::vector<std::string> names{};
	for (const lgx::GpuTime& time : cmd_buf.GpuTimes())
	{
		names.push_back(time.name);
	}
	return names;
}

TEST(Renderer, SceneWithEverything_TimesEachPartOfTheWork)
{
	SceneTest test{};
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	test.camera.bloom = 0.1f;
	test.scene.water = l3d::Water{ .height = -1.0f };
	test.scene.fog = l3d::Fog{};
	test.scene.AddLight(l3d::SpotLight{ .casts_shadows = true });
	test.scene.SetParticles(std::vector<l3d::Particle>{ { .position = { 0.0f, 0.0f, -2.0f } } });

	const std::vector<std::string> expected = {
		"Scene changes",
		"Sun shadows",
		"Shadows of local lights",
		"Geometry",
		"Ambient occlusion",
		"Sun and sky",
		"Local lights",
		"Reflections",
		"Water",
		"Fog",
		"Transparent things and particles",
		"Temporal antialiasing",
		"Bloom",
		"Tonemapping",
	};
	EXPECT_EQ(get_timed_parts(test), expected);
}

TEST(Renderer, PartsWithNothingToDo_AreNotTimed)
{
	SceneTest test{};
	test.camera.bloom = 0.0f;
	test.scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}), .reflection_distance = 0.0f };
	test.scene.AddLight(l3d::PointLight{});

	EXPECT_EQ(get_timed_parts(test), (std::vector<std::string>{ "Scene changes", "Geometry", "Sun and sky", "Local lights", "Tonemapping" }));
}

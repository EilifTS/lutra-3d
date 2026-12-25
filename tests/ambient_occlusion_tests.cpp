#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <functional>
#include <vector>

namespace
{
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Sun no_sun{ .illuminance = {} };
	constexpr float sky_brightness = 0.8f;
	constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);

	/* White things that are only lit by a sky with the same color in every direction */
	struct OcclusionTest : SceneTest
	{
		explicit OcclusionTest(float occlusion_distance)
		{
			scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(white * sky_brightness) };
			scene.lighting.sky.occlusion_distance = occlusion_distance;
		}

		void AddSquareAt(const l3d::Transform& transform, const l3d::Material& material = { .base_color = white, .roughness = 1.0f })
		{
			scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}
	};

	/* A wall that is seen from the front, and a floor in front of it. They meet in the middle of the image. */
	void AddWallAndFloor(OcclusionTest& test, const lma::vec3& corner, float size, const l3d::Material& material = { .base_color = white, .roughness = 1.0f })
	{
		test.AddSquareAt({ .position = corner, .scale = white * size }, material);
		test.AddSquareAt({ .position = corner, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * size }, material);
	}

	/* What an open surface looks like with a share of the light from the sky */
	Pixel RenderLight(float share)
	{
		OcclusionTest test(0.0f);
		test.scene.lighting.sky = l3d::Sky::Uniform(white * (share * sky_brightness));
		test.scene.lighting.sky.occlusion_distance = 0.0f;
		test.AddSquareAt({ .position = { 0.0f, 0.0f, -1.0f } });
		return test.Render().Middle();
	}

	const lma::vec3 corner{ 0.0f, -1.0f, -2.0f };

	/* The camera looks down at the corner, and sees both sides of it equally well */
	void LookAtTheCorner(OcclusionTest& test, const lma::vec3& origin = {}, float scale = 1.0f)
	{
		test.camera.position = origin + (corner + lma::vec3{ 0.0f, 1.5f, 1.5f }) * scale;
		test.camera.LookAt(origin + corner * scale);
	}

	RenderedImage RenderCorner(float occlusion_distance, const std::function<void(OcclusionTest&)>& change = [](OcclusionTest&) {})
	{
		OcclusionTest test(occlusion_distance);
		AddWallAndFloor(test, corner, 10.0f);
		LookAtTheCorner(test);
		change(test);
		return test.Render();
	}
}

TEST(AmbientOcclusion, OpenSurface_GetsAllOfTheLight)
{
	const Pixel all_light = RenderLight(1.0f);
	for (const float angle : { 0.0f, 0.4f, 0.8f, 1.2f, 1.5f })
	{
		for (const float turn : { 0.0f, 0.5f })
		{
			OcclusionTest test(1.0f);
			test.AddSquareAt({ .position = { 0.0f, 0.0f, -3.0f }, .rotation = lma::quat::RotationZ(turn) * lma::quat::RotationX(-angle), .scale = white * 2.0f });

			const RenderedImage image = test.Render();

			SCOPED_TRACE(testing::Message() << "angle " << angle << ", turn " << turn);
			int darkened_count = 0;
			for (const Pixel& pixel : image.pixels)
			{
				darkened_count += pixel.r < all_light.r - 1 ? 1 : 0;
			}
			EXPECT_EQ(darkened_count, 0);
		}
	}
}

TEST(AmbientOcclusion, InACorner_HalfOfTheLightIsLeft)
{
	/* The pixels have to be small, since the one at the corner is a bit away from it */
	constexpr u32 size = 1025;
	OcclusionTest test(1.0f);
	AddWallAndFloor(test, corner, 10.0f);
	LookAtTheCorner(test);
	l3d::Renderer large_renderer(test.ctx, size, size, lgx::TextureFormat::RGBA8);
	lgx::RenderTarget target(test.ctx, size, size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	large_renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);
	std::vector<Pixel> pixels(size * size);
	lgx::Download(test.ctx, target, pixels.data());

	ExpectNear(pixels[size / 2 * size + size / 2], RenderLight(0.5f), 4);
}

TEST(AmbientOcclusion, AwayFromACorner_ThereIsMoreLight)
{
	const RenderedImage image = RenderCorner(1.0f);

	const int middle = image.Middle().r;
	const int near_middle = image.At(0.0f, 0.15f).r;
	EXPECT_GT(near_middle, middle + 10);
	ExpectNear(image.At(0.0f, 0.9f), RenderLight(1.0f), 1);
	ExpectNear(image.At(0.0f, -0.9f), RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, AlongACorner_IsSmooth)
{
	const RenderedImage image = RenderCorner(1.0f);

	for (const float y : { 0.0f, 0.1f, 0.2f, -0.1f, -0.2f })
	{
		for (const float x : { -0.3f, -0.27f, -0.24f, -0.21f, 0.21f, 0.24f, 0.27f, 0.3f })
		{
			SCOPED_TRACE(testing::Message() << x << ", " << y);
			ExpectNear(image.At(x, y), image.At(0.0f, y), 4);
		}
	}
}

TEST(AmbientOcclusion, WithoutADistance_IsTurnedOff)
{
	const RenderedImage image = RenderCorner(0.0f);

	ExpectNear(image.Middle(), RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, InFrontOfAWall_OnlyDarkensItFromNearby)
{
	const auto render_at = [](float distance_from_wall)
	{
		OcclusionTest test(1.0f);
		test.AddSquareAt({ .position = { 0.0f, 0.0f, -5.0f }, .scale = white * 10.0f });
		test.AddSquareAt({ .position = { 0.0f, 0.0f, -5.0f + distance_from_wall }, .scale = white });
		return test.Render();
	};

	const RenderedImage image_with_nearby_square = render_at(0.2f);
	const RenderedImage image_with_distant_square = render_at(1.5f);

	/* Next to the edge of the square, on both sides of it. An endless edge there would hide 12 percent of the sky. */
	EXPECT_LT(image_with_nearby_square.At(0.25f, 0.0f).r, RenderLight(0.95f).r);
	ExpectNear(image_with_nearby_square.At(0.15f, 0.0f), RenderLight(1.0f), 1);
	ExpectNear(image_with_distant_square.At(0.33f, 0.0f), RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, OtherLights_AreNotAffected)
{
	const auto use_other_lights = [](OcclusionTest& test)
	{
		const float distance = test.scene.lighting.sky.occlusion_distance;
		test.scene.lighting = { .sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f }, .sky = l3d::Sky::Uniform(white * 1e-5f) };
		test.scene.lighting.sky.occlusion_distance = distance;
		test.scene.AddLight(l3d::PointLight{ .position = { 1.0f, 0.0f, -1.0f }, .intensity = white * 0.3f });
	};

	EXPECT_EQ(RenderCorner(1.0f, use_other_lights).pixels, RenderCorner(0.0f, use_other_lights).pixels);
}

TEST(AmbientOcclusion, WithAnOcclusionTexture_UsesTheDarkerOne)
{
	const auto render_with_texture = [](uint8_t occlusion)
	{
		OcclusionTest test(4.0f);
		const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(1, 1, { { occlusion, 0, 0, 255 } }), l3d::TextureContent::Values);
		AddWallAndFloor(test, corner, 10.0f, { .base_color = white, .roughness = 1.0f, .occlusion_texture = texture });
		LookAtTheCorner(test);
		return test.Render().Middle();
	};

	ExpectNear(render_with_texture(204), RenderCorner(4.0f).Middle(), 1);
	ExpectNear(render_with_texture(51), RenderLight(0.2f), 1);
}

TEST(AmbientOcclusion, LargerSceneWithALargerDistance_LooksTheSame)
{
	constexpr float scale = 16.0f;
	OcclusionTest test(scale);
	AddWallAndFloor(test, corner * scale, 10.0f * scale);
	LookAtTheCorner(test, {}, scale);
	test.camera.near_plane *= scale;

	const RenderedImage image = test.Render();
	const RenderedImage expected = RenderCorner(1.0f);

	for (const float y : { -0.4f, -0.2f, 0.0f, 0.2f, 0.4f })
	{
		ExpectNear(image.At(0.1f, y), expected.At(0.1f, y), 1);
	}
}

TEST(AmbientOcclusion, FarFromTheOrigin_LooksTheSame)
{
	const lma::vec3 origin{ 4096.0f, 0.0f, -8192.0f };
	OcclusionTest test(1.0f);
	AddWallAndFloor(test, origin + corner, 10.0f);
	LookAtTheCorner(test, origin);

	const RenderedImage image = test.Render();
	const RenderedImage expected = RenderCorner(1.0f);

	for (const float y : { -0.4f, -0.2f, 0.0f, 0.2f, 0.4f })
	{
		ExpectNear(image.At(0.1f, y), expected.At(0.1f, y), 2);
	}
}

TEST(AmbientOcclusion, AfterResize_LooksTheSame)
{
	const RenderedImage image = RenderCorner(1.0f, [](OcclusionTest& test)
		{
			test.renderer.Resize(test.ctx, 2 * RenderedImage::size, RenderedImage::size / 2);
			test.renderer.Resize(test.ctx, RenderedImage::size, RenderedImage::size);
		});

	EXPECT_EQ(image.pixels, RenderCorner(1.0f).pixels);
}

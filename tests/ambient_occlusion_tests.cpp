#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

namespace
{
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Sun no_sun{ .illuminance = {} };
	const l3d::Material dark{ .base_color = white * 0.1f, .roughness = 1.0f };
	const l3d::Material bright{ .base_color = white, .roughness = 1.0f };

	/* So that the dark material is about as bright in the image as a bright one is with the dim sky */
	constexpr float sky_brightness = 5.5f;
	constexpr float dim_sky_brightness = 0.8f;
	constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);

	/* Things that are only lit by a sky with the same color in every direction. They are dark if nothing else is said, since
	   light that bounces between them would change how much there is. */
	struct OcclusionTest : SceneTest
	{
		explicit OcclusionTest(float occlusion_distance)
		{
			scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(white * sky_brightness) };
			scene.lighting.sky.occlusion_distance = occlusion_distance;
		}

		void AddSquareAt(const l3d::Transform& transform, const l3d::Material& material = dark)
		{
			scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial(material), .transform = transform.ToMatrix() });
		}
	};

	/* A wall that is seen from the front, and a floor in front of it. They meet in the middle of the image. */
	void AddWallAndFloor(OcclusionTest& test, const lma::vec3& corner, float size, const l3d::Material& material = dark)
	{
		test.AddSquareAt({ .position = corner, .scale = white * size }, material);
		test.AddSquareAt({ .position = corner, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * size }, material);
	}

	void SetSkyBrightness(OcclusionTest& test, float brightness)
	{
		const float occlusion_distance = test.scene.lighting.sky.occlusion_distance;
		test.scene.lighting.sky = l3d::Sky::Uniform(white * brightness);
		test.scene.lighting.sky.occlusion_distance = occlusion_distance;
	}

	/* What an open surface looks like with a share of the light from the sky */
	Pixel RenderLight(float share)
	{
		OcclusionTest test(0.0f);
		SetSkyBrightness(test, share * sky_brightness);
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

	RenderedImage RenderCorner(float occlusion_distance, const std::function<void(OcclusionTest&)>& change = [](OcclusionTest&) {}, const l3d::Material& material = dark)
	{
		OcclusionTest test(occlusion_distance);
		AddWallAndFloor(test, corner, 10.0f, material);
		LookAtTheCorner(test);
		change(test);
		return test.Render();
	}
}

TEST(AmbientOcclusion, OpenSurface_GetsAllOfTheLight)
{
	const l3d::Material mirror{ .base_color = white * 0.1f, .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Material metal{ .base_color = white * 0.1f, .metallic = 1.0f, .roughness = 0.5f };
	for (const float angle : { 0.0f, 0.4f, 0.8f, 1.2f, 1.5f })
	{
		for (const l3d::Material& material : { dark, bright, metal, mirror })
		{
			const auto render = [&](float occlusion_distance)
			{
				OcclusionTest test(occlusion_distance);
				test.AddSquareAt({ .position = { 0.0f, 0.0f, -3.0f }, .rotation = lma::quat::RotationZ(0.5f * angle) * lma::quat::RotationX(-angle), .scale = white * 2.0f }, material);
				return test.Render();
			};

			const RenderedImage image = render(1.0f);
			const RenderedImage expected = render(0.0f);

			SCOPED_TRACE(testing::Message() << "angle " << angle << ", roughness " << material.roughness << ", metallic " << material.metallic);
			int darkened_count = 0;
			for (size_t i = 0; i < image.pixels.size(); i++)
			{
				darkened_count += image.pixels[i].r < expected.pixels[i].r - 1 ? 1 : 0;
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

TEST(AmbientOcclusion, InABrightMirror_ReflectsWhatHidesTheSky)
{
	const l3d::Material mirror{ .base_color = white, .metallic = 1.0f, .roughness = 0.0f };
	const auto render_in_corner = [&](float occlusion_distance, float brightness)
	{
		return RenderCorner(occlusion_distance, [&](OcclusionTest& test) { SetSkyBrightness(test, brightness); }, mirror).Middle();
	};

	const Pixel in_corner = render_in_corner(4.0f, dim_sky_brightness);

	EXPECT_LT(in_corner.r, render_in_corner(0.0f, dim_sky_brightness).r - 3);
	EXPECT_GT(in_corner.r, render_in_corner(0.0f, 0.75f * dim_sky_brightness).r);
}

TEST(AmbientOcclusion, InABrightCorner_LightBouncesBetweenTheSides)
{
	const auto render_in_corner = [](float occlusion_distance, float brightness)
	{
		return RenderCorner(occlusion_distance, [&](OcclusionTest& test) { SetSkyBrightness(test, brightness); }, bright).Middle();
	};

	const Pixel in_corner = render_in_corner(4.0f, dim_sky_brightness);

	EXPECT_LT(in_corner.r, render_in_corner(0.0f, dim_sky_brightness).r - 3);
	EXPECT_GT(in_corner.r, render_in_corner(0.0f, 0.75f * dim_sky_brightness).r);
}

TEST(AmbientOcclusion, InAColoredCorner_BouncedLightHasTheSameColor)
{
	const l3d::Material red{ .base_color = { 1.0f, 0.1f, 0.1f }, .roughness = 1.0f };
	const auto render_in_corner = [&](float occlusion_distance)
	{
		return RenderCorner(occlusion_distance, [](OcclusionTest& test) { SetSkyBrightness(test, dim_sky_brightness); }, red).Middle();
	};

	const Pixel in_corner = render_in_corner(4.0f);
	const Pixel without_occlusion = render_in_corner(0.0f);

	const float red_share = static_cast<float>(in_corner.r) / without_occlusion.r;
	const float green_share = static_cast<float>(in_corner.g) / without_occlusion.g;
	EXPECT_GT(red_share, green_share + 0.1f);
}

namespace
{
	/* A box on a dark metal floor, seen from above at an angle. The position is relative to what the camera looks at. */
	RenderedImage RenderBoxOnMetal(float occlusion_distance, const lma::vec3& position, float roughness)
	{
		const l3d::Material metal{ .base_color = white * 0.1f, .metallic = 1.0f, .roughness = roughness };
		const lma::vec3 target{ 0.0f, -1.0f, 0.0f };
		OcclusionTest test(occlusion_distance);
		test.AddSquareAt({ .position = target, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 10.0f }, metal);

		constexpr float half_size = 0.3f;
		const lma::vec3 middle = target + position;
		test.AddSquareAt({ .position = middle + lma::vec3{ 0.0f, 0.0f, half_size }, .scale = white * half_size });
		test.AddSquareAt({ .position = middle + lma::vec3{ half_size, 0.0f, 0.0f }, .rotation = lma::quat::RotationY(quarter_turn), .scale = white * half_size });
		test.AddSquareAt({ .position = middle + lma::vec3{ 0.0f, half_size, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * half_size });

		test.camera.position = { 0.0f, 0.0f, 1.5f };
		test.camera.LookAt(target);
		return test.Render();
	}

	constexpr float box_height = 0.3f;
}

/* The box is as close to the middle of the image in both cases, but only in the way of the reflection in one of them */
TEST(AmbientOcclusion, InAReflection_OnlyDarkensWhatIsHidden)
{
	/* A rough reflection is wider, so the box has to be further to the side to not be in it */
	struct Case
	{
		float roughness{};
		float distance{};
	};
	for (const auto& [roughness, distance] : { Case{ 0.0f, 0.4f }, Case{ 0.2f, 0.5f } })
	{
		SCOPED_TRACE(testing::Message() << "roughness " << roughness);
		const lma::vec3 behind{ 0.0f, box_height, -distance };
		const lma::vec3 beside{ -distance, box_height, 0.0f };
		const Pixel open = RenderBoxOnMetal(0.0f, behind, roughness).Middle();

		const Pixel hidden = RenderBoxOnMetal(1.0f, behind, roughness).Middle();
		const Pixel visible = RenderBoxOnMetal(1.0f, beside, roughness).Middle();

		EXPECT_LT(hidden.r, open.r - 60);
		ExpectNear(visible, open, 8);
	}
}

/* A rough surface blurs its reflections in every direction, also to the sides of what is reflected */
TEST(AmbientOcclusion, InARoughReflection_TheSidesAreSoft)
{
	const RenderedImage image = RenderBoxOnMetal(1.0f, { 0.0f, box_height, -0.4f }, 0.35f);

	/* From the middle of the reflection to the right */
	constexpr int middle = RenderedImage::size / 2;
	const auto get_brightness = [&](int x) { return image.pixels[middle * RenderedImage::size + x].r; };
	int largest_step = 0;
	for (int x = middle; x < RenderedImage::size - 1; x++)
	{
		largest_step = std::max(largest_step, std::abs(get_brightness(x + 1) - get_brightness(x)));
	}
	EXPECT_GT(get_brightness(middle + 13), get_brightness(middle) + 40);
	EXPECT_LE(largest_step, 11);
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
		AddWallAndFloor(test, corner, 10.0f, { .base_color = dark.base_color, .roughness = 1.0f, .occlusion_texture = texture });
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

/* Every pixel looks at other things around it, which gives neighbors with nothing in common different results */
TEST(AmbientOcclusion, WithTemporalAntialiasing_TinyDetailsAreEven)
{
	/* Squares as large as a pixel, at depths that repeat after a few of them. Those with the same one should look the same. */
	constexpr int repeat = 5;
	constexpr int largest_offset = 20;
	OcclusionTest test(1.5f);
	const l3d::MeshHandle square = AddSquare(test.scene);
	const l3d::MaterialHandle material = test.scene.AddMaterial(dark);
	for (int y = -largest_offset; y <= largest_offset; y++)
	{
		for (int x = -largest_offset; x <= largest_offset; x++)
		{
			const int place_in_repeat = (y + largest_offset) % repeat * repeat + (x + largest_offset) % repeat;
			const int layer = 7 * place_in_repeat % (repeat * repeat);
			const float distance = 4.0f + 0.12f * static_cast<float>(layer);
			const float pixel_size = 2.0f * distance / RenderedImage::size;
			const l3d::Transform transform{ .position = { static_cast<float>(x) * pixel_size, static_cast<float>(y) * pixel_size, -distance }, .scale = white * (0.5f * pixel_size) };
			test.scene.AddInstance({ .mesh = square, .material = material, .transform = transform.ToMatrix() });
		}
	}
	const auto get_unevenness = [](const RenderedImage& image)
	{
		constexpr int middle = RenderedImage::size / 2;
		int sum = 0;
		for (int y = middle - 12; y <= middle + 12; y++)
		{
			for (int x = middle - 12; x <= middle + 12 - repeat; x++)
			{
				const Pixel pixel = image.pixels[y * RenderedImage::size + x];
				const Pixel same_depth = image.pixels[y * RenderedImage::size + x + repeat];
				sum += std::abs(pixel.r - same_depth.r);
			}
		}
		return sum;
	};
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	const int first_unevenness = get_unevenness(test.Render());
	for (int i = 0; i < 30; i++)
	{
		test.Render();
	}
	const int settled_unevenness = get_unevenness(test.Render());

	EXPECT_LT(settled_unevenness, first_unevenness / 3);
}

TEST(AmbientOcclusion, WithTemporalAntialiasing_StillImageDoesNotFlicker)
{
	OcclusionTest test(1.0f);
	AddWallAndFloor(test, corner, 10.0f);
	LookAtTheCorner(test);
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);
	for (int i = 0; i < 30; i++)
	{
		test.Render();
	}
	RenderedImage last_image = test.Render();

	/* The pixels right at the corner are on another side of it in some images, and those at the edge of the image have less
	   around them to average */
	constexpr int largest_allowed_change = 8;
	for (int i = 0; i < 16; i++)
	{
		const RenderedImage image = test.Render();

		int largest_change = 0;
		for (size_t pixel = 0; pixel < image.pixels.size(); pixel++)
		{
			largest_change = std::max(largest_change, std::abs(image.pixels[pixel].r - last_image.pixels[pixel].r));
		}
		EXPECT_LE(largest_change, largest_allowed_change);
		last_image = image;
	}
}

TEST(AmbientOcclusion, WithTemporalAntialiasing_FirstImageIsTheSameAsWithout)
{
	const auto use_antialiasing = [](OcclusionTest& test) { test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal); };

	const RenderedImage image = RenderCorner(1.0f, use_antialiasing);
	const RenderedImage expected = RenderCorner(1.0f);

	for (const float y : { -0.4f, -0.2f, 0.0f, 0.2f, 0.4f })
	{
		ExpectNear(image.At(0.1f, y), expected.At(0.1f, y), 1);
	}
}

TEST(AmbientOcclusion, WithAnEnvironment_IsTheSameAsWithTheSky)
{
	lgx::HdrImage panorama(2, 1);
	for (u32 i = 0; i < 2 * 4; i++)
	{
		panorama.SetData(i, sky_brightness);
	}
	const auto use_environment = [&panorama](OcclusionTest& test)
	{
		SetSkyBrightness(test, 0.0f);
		test.scene.lighting.sky.environment = test.scene.AddEnvironment(panorama);
	};

	const Pixel with_environment = RenderCorner(0.5f, use_environment).Middle();

	EXPECT_LT(with_environment.r, RenderLight(0.8f).r);
	ExpectNear(with_environment, RenderCorner(0.5f).Middle(), 1);
}

#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <cstdlib>
#include <utility>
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
	   light that bounces between them would change how much there is. Reflections of the image would replace what the
	   occlusion does to those of the sky. */
	struct OcclusionTest : SceneTest
	{
		explicit OcclusionTest(float occlusion_distance)
		{
			scene.lighting = { .sun = no_sun, .sky = l3d::Sky::Uniform(white * sky_brightness), .reflection_distance = 0.0f };
			scene.lighting.sky.occlusion_distance = occlusion_distance;
		}

		l3d::InstanceHandle AddSquareAt(const l3d::Transform& transform, l3d::MaterialHandle material)
		{
			return scene.AddInstance({ .mesh = square, .material = material, .transform = transform.ToMatrix() });
		}

		l3d::InstanceHandle AddSquareAt(const l3d::Transform& transform, const l3d::Material& material = dark)
		{
			return AddSquareAt(transform, scene.AddMaterial(material));
		}

		void SetSkyBrightness(float brightness)
		{
			const float occlusion_distance = scene.lighting.sky.occlusion_distance;
			scene.lighting.sky = l3d::Sky::Uniform(white * brightness);
			scene.lighting.sky.occlusion_distance = occlusion_distance;
		}

		/* What an open surface looks like with a share of the light from the sky. It is far behind everything else. */
		Pixel RenderLight(float share)
		{
			const lma::vec3 far_behind{ 0.0f, 0.0f, 1000.0f };
			const l3d::InstanceHandle open_square = AddSquareAt({ .position = far_behind + lma::vec3{ 0.0f, 0.0f, -1.0f } });
			const l3d::Camera camera_before = std::exchange(camera, { .position = far_behind, .vertical_field_of_view = camera.vertical_field_of_view });
			const l3d::Lighting lighting_before = scene.lighting;
			scene.lighting.sky = l3d::Sky::Uniform(white * (share * sky_brightness));
			scene.lighting.sky.occlusion_distance = 0.0f;

			const Pixel pixel = Render().Middle();

			scene.lighting = lighting_before;
			camera = camera_before;
			scene.RemoveInstance(open_square);
			return pixel;
		}

		l3d::MeshHandle square{ AddSquare(scene) };
	};

	const lma::vec3 corner{ 0.0f, -1.0f, -2.0f };

	/* A wall that is seen from the front, and a floor in front of it. They meet in the middle of the image. */
	struct CornerTest : OcclusionTest
	{
		/* The size of everything is multiplied by the scale */
		explicit CornerTest(float occlusion_distance, const l3d::Material& corner_material = dark, const lma::vec3& origin = {}, float scale = 1.0f)
			: OcclusionTest(occlusion_distance)
			, material(scene.AddMaterial(corner_material))
		{
			const lma::vec3 position = origin + corner * scale;
			AddSquareAt({ .position = position, .scale = white * (10.0f * scale) }, material);
			AddSquareAt({ .position = position, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * (10.0f * scale) }, material);

			/* The camera looks down at the corner, and sees both sides of it equally well */
			camera.position = origin + (corner + lma::vec3{ 0.0f, 1.5f, 1.5f }) * scale;
			camera.LookAt(position);
		}

		RenderedImage RenderWithDistance(float occlusion_distance)
		{
			scene.lighting.sky.occlusion_distance = occlusion_distance;
			return Render();
		}

		l3d::MaterialHandle material{};
	};
}

TEST(AmbientOcclusion, OpenSurface_GetsAllOfTheLight)
{
	const l3d::Material mirror{ .base_color = white * 0.1f, .metallic = 1.0f, .roughness = 0.0f };
	const l3d::Material metal{ .base_color = white * 0.1f, .metallic = 1.0f, .roughness = 0.5f };
	OcclusionTest test(1.0f);
	const l3d::MaterialHandle square_material = test.scene.AddMaterial({});
	const l3d::InstanceHandle square = test.AddSquareAt({}, square_material);
	for (const float angle : { 0.0f, 0.4f, 0.8f, 1.2f, 1.5f })
	{
		const l3d::Transform transform{ .position = { 0.0f, 0.0f, -3.0f }, .rotation = lma::quat::RotationZ(0.5f * angle) * lma::quat::RotationX(-angle), .scale = white * 2.0f };
		test.scene.SetTransform(square, transform.ToMatrix());
		for (const l3d::Material& material : { dark, bright, metal, mirror })
		{
			test.scene.SetMaterial(square_material, material);
			test.scene.lighting.sky.occlusion_distance = 1.0f;
			const RenderedImage image = test.Render();
			test.scene.lighting.sky.occlusion_distance = 0.0f;
			const RenderedImage expected = test.Render();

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
	CornerTest test(1.0f);
	l3d::Renderer large_renderer(test.ctx, size, size, lgx::TextureFormat::RGBA8, l3d::PipelineCreation::OnFirstUse);
	lgx::RenderTarget target(test.ctx, size, size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	large_renderer.Render(cmd_buf, test.scene, test.camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);
	std::vector<Pixel> pixels(size * size);
	lgx::Download(test.ctx, target, pixels.data());

	ExpectNear(pixels[size / 2 * size + size / 2], test.RenderLight(0.5f), 4);
}

TEST(AmbientOcclusion, AwayFromACorner_ThereIsMoreLight)
{
	CornerTest test(1.0f);

	const RenderedImage image = test.Render();

	const int middle = image.Middle().r;
	const int near_middle = image.At(0.0f, 0.15f).r;
	EXPECT_GT(near_middle, middle + 10);
	ExpectNear(image.At(0.0f, 0.9f), test.RenderLight(1.0f), 1);
	ExpectNear(image.At(0.0f, -0.9f), test.RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, InABrightMirror_ReflectsWhatHidesTheSky)
{
	const l3d::Material mirror{ .base_color = white, .metallic = 1.0f, .roughness = 0.0f };
	CornerTest test(4.0f, mirror);
	const auto render_in_corner = [&](float occlusion_distance, float brightness)
	{
		test.SetSkyBrightness(brightness);
		return test.RenderWithDistance(occlusion_distance).Middle();
	};

	const Pixel in_corner = render_in_corner(4.0f, dim_sky_brightness);

	EXPECT_LT(in_corner.r, render_in_corner(0.0f, dim_sky_brightness).r - 3);
	EXPECT_GT(in_corner.r, render_in_corner(0.0f, 0.75f * dim_sky_brightness).r);
}

TEST(AmbientOcclusion, InABrightCorner_LightBouncesBetweenTheSides)
{
	CornerTest test(4.0f, bright);
	const auto render_in_corner = [&](float occlusion_distance, float brightness)
	{
		test.SetSkyBrightness(brightness);
		return test.RenderWithDistance(occlusion_distance).Middle();
	};

	const Pixel in_corner = render_in_corner(4.0f, dim_sky_brightness);

	EXPECT_LT(in_corner.r, render_in_corner(0.0f, dim_sky_brightness).r - 3);
	EXPECT_GT(in_corner.r, render_in_corner(0.0f, 0.75f * dim_sky_brightness).r);
}

TEST(AmbientOcclusion, InAColoredCorner_BouncedLightHasTheSameColor)
{
	const l3d::Material red{ .base_color = { 1.0f, 0.1f, 0.1f }, .roughness = 1.0f };
	CornerTest test(4.0f, red);
	test.SetSkyBrightness(dim_sky_brightness);

	const Pixel in_corner = test.Render().Middle();
	const Pixel without_occlusion = test.RenderWithDistance(0.0f).Middle();

	const float red_share = static_cast<float>(in_corner.r) / without_occlusion.r;
	const float green_share = static_cast<float>(in_corner.g) / without_occlusion.g;
	EXPECT_GT(red_share, green_share + 0.1f);
}

namespace
{
	/* A box on a dark metal floor, seen from above at an angle */
	struct BoxOnMetalTest : OcclusionTest
	{
		BoxOnMetalTest()
			: OcclusionTest(1.0f)
		{
			AddSquareAt({ .position = target, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * 10.0f }, metal);
			camera.position = { 0.0f, 0.0f, 1.5f };
			camera.LookAt(target);
		}

		/* The position of the box is relative to what the camera looks at */
		RenderedImage RenderBox(float occlusion_distance, const lma::vec3& position, float roughness)
		{
			scene.lighting.sky.occlusion_distance = occlusion_distance;
			scene.SetMaterial(metal, { .base_color = white * 0.1f, .metallic = 1.0f, .roughness = roughness });

			constexpr float half_size = 0.3f;
			const lma::vec3 middle = target + position;
			scene.SetTransform(front, l3d::Transform{ .position = middle + lma::vec3{ 0.0f, 0.0f, half_size }, .scale = white * half_size }.ToMatrix());
			scene.SetTransform(side, l3d::Transform{ .position = middle + lma::vec3{ half_size, 0.0f, 0.0f }, .rotation = lma::quat::RotationY(quarter_turn), .scale = white * half_size }.ToMatrix());
			scene.SetTransform(top, l3d::Transform{ .position = middle + lma::vec3{ 0.0f, half_size, 0.0f }, .rotation = lma::quat::RotationX(-quarter_turn), .scale = white * half_size }.ToMatrix());
			return Render();
		}

		const lma::vec3 target{ 0.0f, -1.0f, 0.0f };
		l3d::MaterialHandle metal{ scene.AddMaterial({}) };
		l3d::InstanceHandle front{ AddSquareAt({}) };
		l3d::InstanceHandle side{ AddSquareAt({}) };
		l3d::InstanceHandle top{ AddSquareAt({}) };
	};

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
	BoxOnMetalTest test{};
	for (const auto& [roughness, distance] : { Case{ 0.0f, 0.4f }, Case{ 0.2f, 0.5f } })
	{
		SCOPED_TRACE(testing::Message() << "roughness " << roughness);
		const lma::vec3 behind{ 0.0f, box_height, -distance };
		const lma::vec3 beside{ -distance, box_height, 0.0f };
		const Pixel open = test.RenderBox(0.0f, behind, roughness).Middle();

		const Pixel hidden = test.RenderBox(1.0f, behind, roughness).Middle();
		const Pixel visible = test.RenderBox(1.0f, beside, roughness).Middle();

		EXPECT_LT(hidden.r, open.r - 60);
		ExpectNear(visible, open, 8);
	}
}

/* A rough surface blurs its reflections in every direction, also to the sides of what is reflected */
TEST(AmbientOcclusion, InARoughReflection_TheSidesAreSoft)
{
	BoxOnMetalTest test{};

	const RenderedImage image = test.RenderBox(1.0f, { 0.0f, box_height, -0.4f }, 0.35f);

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
	const RenderedImage image = CornerTest(1.0f).Render();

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
	CornerTest test(0.0f);

	ExpectNear(test.Render().Middle(), test.RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, InFrontOfAWall_OnlyDarkensItFromNearby)
{
	OcclusionTest test(1.0f);
	test.AddSquareAt({ .position = { 0.0f, 0.0f, -5.0f }, .scale = white * 10.0f });
	const l3d::InstanceHandle square = test.AddSquareAt({});
	const auto render_at = [&](float distance_from_wall)
	{
		test.scene.SetTransform(square, l3d::Transform{ .position = { 0.0f, 0.0f, -5.0f + distance_from_wall }, .scale = white }.ToMatrix());
		return test.Render();
	};

	const RenderedImage image_with_nearby_square = render_at(0.2f);
	const RenderedImage image_with_distant_square = render_at(1.5f);

	/* Next to the edge of the square, on both sides of it. An endless edge there would hide 12 percent of the sky. */
	EXPECT_LT(image_with_nearby_square.At(0.25f, 0.0f).r, test.RenderLight(0.95f).r);
	ExpectNear(image_with_nearby_square.At(0.15f, 0.0f), test.RenderLight(1.0f), 1);
	ExpectNear(image_with_distant_square.At(0.33f, 0.0f), test.RenderLight(1.0f), 1);
}

TEST(AmbientOcclusion, OtherLights_AreNotAffected)
{
	CornerTest test(1.0f);
	test.SetSkyBrightness(1e-5f);
	test.scene.lighting.sun = { .direction = { 0.0f, -1.0f, -1.0f }, .illuminance = white * 2.0f };
	test.scene.AddLight(l3d::PointLight{ .position = { 1.0f, 0.0f, -1.0f }, .intensity = white * 0.3f });

	const RenderedImage image = test.RenderWithDistance(1.0f);

	EXPECT_EQ(image.pixels, test.RenderWithDistance(0.0f).pixels);
}

TEST(AmbientOcclusion, WithAnOcclusionTexture_UsesTheDarkerOne)
{
	CornerTest test(4.0f);
	const Pixel without_texture = test.Render().Middle();
	const auto render_with_texture = [&test](uint8_t occlusion)
	{
		const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(1, 1, { { occlusion, 0, 0, 255 } }), l3d::TextureContent::Values);
		test.scene.SetMaterial(test.material, { .base_color = dark.base_color, .roughness = 1.0f, .occlusion_texture = texture });
		return test.Render().Middle();
	};

	ExpectNear(render_with_texture(204), without_texture, 1);
	ExpectNear(render_with_texture(51), test.RenderLight(0.2f), 1);
}

TEST(AmbientOcclusion, LargerSceneWithALargerDistance_LooksTheSame)
{
	constexpr float scale = 16.0f;
	CornerTest test(scale, dark, {}, scale);
	test.camera.near_plane *= scale;

	const RenderedImage image = test.Render();
	const RenderedImage expected = CornerTest(1.0f).Render();

	for (const float y : { -0.4f, -0.2f, 0.0f, 0.2f, 0.4f })
	{
		ExpectNear(image.At(0.1f, y), expected.At(0.1f, y), 1);
	}
}

TEST(AmbientOcclusion, FarFromTheOrigin_LooksTheSame)
{
	const lma::vec3 origin{ 4096.0f, 0.0f, -8192.0f };
	CornerTest test(1.0f, dark, origin);

	const RenderedImage image = test.Render();
	const RenderedImage expected = CornerTest(1.0f).Render();

	for (const float y : { -0.4f, -0.2f, 0.0f, 0.2f, 0.4f })
	{
		ExpectNear(image.At(0.1f, y), expected.At(0.1f, y), 2);
	}
}

TEST(AmbientOcclusion, AfterResize_LooksTheSame)
{
	CornerTest test(1.0f);
	test.renderer.Resize(test.ctx, 2 * RenderedImage::size, RenderedImage::size / 2);
	test.renderer.Resize(test.ctx, RenderedImage::size, RenderedImage::size);

	EXPECT_EQ(test.Render().pixels, CornerTest(1.0f).Render().pixels);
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
	CornerTest test(1.0f);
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
	CornerTest test(1.0f);
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	const RenderedImage image = test.Render();
	const RenderedImage expected = CornerTest(1.0f).Render();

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
	CornerTest test(0.5f);
	const Pixel with_sky = test.Render().Middle();
	test.SetSkyBrightness(0.0f);
	test.scene.lighting.sky.environment = test.scene.AddEnvironment(std::move(panorama));

	const Pixel with_environment = test.Render().Middle();

	EXPECT_LT(with_environment.r, test.RenderLight(0.8f).r);
	ExpectNear(with_environment, with_sky, 1);
}

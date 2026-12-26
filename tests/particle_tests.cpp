#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <array>
#include <cmath>
#include <vector>

namespace
{
	constexpr float quarter_turn = 0.5f * static_cast<float>(lma::pi);
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const Pixel black{ 0, 0, 0, 255 };
	const l3d::Lighting no_light{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };

	/* In the dark, where only what gives off light is seen */
	struct ParticleTest : SceneTest
	{
		ParticleTest() { scene.lighting = no_light; }

		RenderedImage RenderParticles(const std::vector<l3d::Particle>& particles)
		{
			scene.SetParticles(particles);
			return Render();
		}

		l3d::InstanceHandle AddGlowingSquare(const lma::vec3& color, const l3d::Transform& transform, float opacity = 1.0f)
		{
			const l3d::Transparency transparency = opacity < 1.0f ? l3d::Transparency::Fade : l3d::Transparency::None;
			const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = {}, .emissive = color, .transparency = transparency, .opacity = opacity, .double_sided = true });
			return scene.AddInstance({ .mesh = AddSquare(scene), .material = material, .transform = transform.ToMatrix() });
		}

		/* What a particle that gives off half of this color looks like. The tone mapping changes brighter colors. */
		Pixel RenderHalf(const Pixel& color)
		{
			return RenderSky(lma::vec3{ static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b) } * (0.5f / 255.0f));
		}

		l3d::TextureHandle AddTexture(u32 width, u32 height, const std::vector<Pixel>& pixels)
		{
			return scene.AddTexture(CreateImage(width, height, pixels), l3d::TextureContent::Color);
		}

		/* A square with hard edges */
		l3d::ParticleLookHandle full{ scene.AddParticleLook({ .texture = AddTexture(1, 1, { { 255, 255, 255, 255 } }), .softness = 0.0f }) };
	};
}

TEST(Particles, WithoutOpacity_AddTheirLightToWhatIsBehindThem)
{
	ParticleTest test{};
	test.AddGlowingSquare({ 0.0f, 0.4f, 0.0f }, { .position = { 0.0f, 0.0f, -3.0f } });

	const Pixel pixel = test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .opacity = 0.0f, .emissive = { 0.3f, 0.1f, 0.0f }, .look = test.full } }).Middle();

	ExpectNear(pixel, test.RenderSky({ 0.3f, 0.5f, 0.0f }), 1);
}

TEST(Particles, WithOpacity_HideAPartOfWhatIsBehindThem)
{
	ParticleTest test{};
	test.AddGlowingSquare({ 0.0f, 0.4f, 0.0f }, { .position = { 0.0f, 0.0f, -3.0f } });

	const Pixel pixel = test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .opacity = 0.25f, .emissive = { 0.2f, 0.0f, 0.0f }, .look = test.full } }).Middle();

	ExpectNear(pixel, test.RenderSky({ 0.2f, 0.3f, 0.0f }), 1);
}

TEST(Particles, BehindSomethingElse_AreHidden)
{
	ParticleTest test{};
	test.AddGlowingSquare({ 0.0f, 0.4f, 0.0f }, { .position = { 0.0f, 0.0f, -2.0f } });

	const Pixel pixel = test.RenderParticles({ { .position = { 0.0f, 0.0f, -3.0f }, .emissive = white, .look = test.full } }).Middle();

	ExpectNear(pixel, test.RenderSky({ 0.0f, 0.4f, 0.0f }), 0);
}

TEST(Particles, AmongTransparentThings_AreDrawnFromBackToFront_ForEachCamera)
{
	ParticleTest test{};
	const lma::vec3 red{ 0.8f, 0.0f, 0.0f };
	const lma::vec3 green{ 0.0f, 0.8f, 0.0f };
	const lma::vec3 blue{ 0.0f, 0.0f, 0.8f };
	test.AddGlowingSquare(green, { .position = { 0.0f, 0.0f, -3.0f } }, 0.5f);
	const auto create_particle = [&test](float z, const lma::vec3& color) { return l3d::Particle{ .position = { 0.0f, 0.0f, z }, .opacity = 0.5f, .emissive = color * 0.5f, .look = test.full }; };
	const std::vector<l3d::Particle> particles = { create_particle(-2.0f, red), create_particle(-5.0f, red), create_particle(-4.0f, blue) };

	const Pixel from_the_front = test.RenderParticles(particles).Middle();
	test.camera = { .position = { 0.0f, 0.0f, -7.0f }, .rotation = lma::quat::RotationY(2.0f * quarter_turn) };
	const Pixel from_behind = test.Render().Middle();

	ExpectNear(from_the_front, test.RenderSky(red * (0.5f + 0.0625f) + green * 0.25f + blue * 0.125f), 1);
	ExpectNear(from_behind, test.RenderSky(red * (0.5f + 0.0625f) + green * 0.125f + blue * 0.25f), 1);
}

TEST(Particles, FromEveryDirection_AreSquaresOfTheirSize)
{
	const lma::vec3 position{ 30.0f, -20.0f, 10.0f };
	ParticleTest test{};
	test.scene.SetParticles(std::array{ l3d::Particle{ .position = position, .size = 2.0f, .emissive = white, .look = test.full } });
	const Pixel lit = test.RenderSky(white);
	for (const lma::vec3& direction : { lma::vec3{ 0.0f, 0.0f, -1.0f }, lma::vec3{ 1.0f, 0.0f, 0.0f }, lma::vec3{ 0.0f, -1.0f, 0.0f }, lma::vec3{ 0.0f, 1.0f, 0.0f }, lma::vec3{ -0.6f, 0.64f, 0.48f } })
	{
		test.camera.position = position - direction * 2.0f;
		test.camera.LookAt(position);

		const RenderedImage image = test.Render();

		SCOPED_TRACE(testing::Message() << "towards " << direction.x() << ", " << direction.y() << ", " << direction.z());
		for (const auto& [x, y] : { std::pair{ 0.45f, 0.45f }, { -0.45f, 0.45f }, { 0.45f, -0.45f }, { -0.45f, -0.45f } })
		{
			ExpectNear(image.At(x, y), lit, 0);
		}
		for (const auto& [x, y] : { std::pair{ 0.55f, 0.0f }, { -0.55f, 0.0f }, { 0.0f, 0.55f }, { 0.0f, -0.55f } })
		{
			ExpectNear(image.At(x, y), black, 0);
		}
	}
}

/* The texture is red in the top left, green in the top right, blue in the bottom left and white in the bottom right */
TEST(Particles, WithATurn_GoCounterclockwise)
{
	ParticleTest test{};
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({
		.texture = test.AddTexture(2, 2, { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 255, 255 } }),
		.softness = 0.0f,
	});
	const l3d::Particle particle{ .position = { 0.0f, 0.0f, -2.0f }, .size = 2.0f, .emissive = white * 0.5f, .look = look };
	l3d::Particle turned = particle;
	turned.turn = quarter_turn;

	const RenderedImage image = test.RenderParticles({ particle });
	const RenderedImage turned_image = test.RenderParticles({ turned });

	ExpectNear(image.At(-0.45f, 0.45f), test.RenderHalf({ 255, 0, 0, 255 }), 0);
	ExpectNear(image.At(0.45f, 0.45f), test.RenderHalf({ 0, 255, 0, 255 }), 0);
	ExpectNear(image.At(-0.45f, -0.45f), test.RenderHalf({ 0, 0, 255, 255 }), 0);
	ExpectNear(turned_image.At(-0.45f, -0.45f), test.RenderHalf({ 255, 0, 0, 255 }), 0);
	ExpectNear(turned_image.At(-0.45f, 0.45f), test.RenderHalf({ 0, 255, 0, 255 }), 0);
	ExpectNear(turned_image.At(0.45f, -0.45f), test.RenderHalf({ 0, 0, 255, 255 }), 0);
}

/* The upper half of the texture is red and the lower one green */
TEST(Particles, WithAStretch_AreLongerAlongIt)
{
	ParticleTest test{};
	const Pixel red{ 255, 0, 0, 255 };
	const Pixel green{ 0, 255, 0, 255 };
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = test.AddTexture(1, 2, { red, green }), .softness = 0.0f });
	l3d::Particle particle{ .position = { 0.0f, 0.0f, -2.0f }, .size = 0.4f, .stretch = { 2.0f, 0.0f, 0.0f }, .turn = 1.0f, .emissive = white * 0.5f, .look = look };

	const RenderedImage to_the_right = test.RenderParticles({ particle });
	particle.stretch = { 0.0f, 0.0f, -2.0f };
	particle.turn = 0.0f;
	const RenderedImage away_from_the_camera = test.RenderParticles({ particle });

	ExpectNear(to_the_right.At(0.55f, 0.0f), test.RenderHalf(red), 0);
	ExpectNear(to_the_right.At(-0.55f, 0.0f), test.RenderHalf(green), 0);
	ExpectNear(to_the_right.At(0.65f, 0.0f), black, 0);
	ExpectNear(to_the_right.At(-0.65f, 0.0f), black, 0);
	ExpectNear(to_the_right.At(0.3f, 0.15f), black, 0);
	EXPECT_NE(away_from_the_camera.At(0.0f, 0.03f), black);
	ExpectNear(away_from_the_camera.At(0.3f, 0.0f), black, 0);
}

TEST(Particles, WithAnAnimation_ShowTheFrame)
{
	ParticleTest test{};
	const std::array<Pixel, 6> colors = { { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 0, 255 }, { 0, 255, 255, 255 }, { 255, 0, 255, 255 } } };
	constexpr u32 columns = 3;
	constexpr u32 rows = 2;
	constexpr u32 frame_size = 32;
	std::vector<Pixel> pixels{};
	for (u32 y = 0; y < rows * frame_size; y++)
	{
		for (u32 x = 0; x < columns * frame_size; x++)
		{
			pixels.push_back(colors[(y / frame_size) * columns + x / frame_size]);
		}
	}
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = test.AddTexture(columns * frame_size, rows * frame_size, pixels), .columns = columns, .rows = rows, .softness = 0.0f });
	const auto render_frame = [&](float frame) { return test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .size = 1.0f, .emissive = white * 0.5f, .frame = frame, .look = look } }); };

	for (u32 frame = 0; frame < colors.size(); frame++)
	{
		const RenderedImage image = render_frame(static_cast<float>(frame));

		/* Everything in the square, whose edges are at a quarter of the image. The frames next to it have other colors. */
		const Pixel expected = test.RenderHalf(colors[frame]);
		SCOPED_TRACE(frame);
		for (const float x : { -0.24f, 0.0f, 0.24f })
		{
			for (const float y : { -0.24f, 0.0f, 0.24f })
			{
				ExpectNear(image.At(x, y), expected, 1);
			}
		}
	}
	const Pixel between = render_frame(1.25f).Middle();
	const Pixel after_the_last = render_frame(9.5f).Middle();
	ExpectNear(between, test.RenderSky({ 0.0f, 0.375f, 0.125f }), 1);
	ExpectNear(after_the_last, test.RenderHalf(colors.back()), 1);
}

TEST(Particles, WithoutALook_AreRoundSpots)
{
	ParticleTest test{};

	const RenderedImage image = test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .size = 2.0f, .emissive = white } });

	ExpectNear(image.Middle(), test.RenderSky(white), 1);
	EXPECT_GT(image.At(0.3f, 0.0f).r, image.At(0.4f, 0.0f).r);
	EXPECT_GT(image.At(0.4f, 0.0f).r, 0);
	ExpectNear(image.At(0.4f, 0.4f), black, 0);
	ExpectNear(image.At(-0.4f, 0.4f), black, 0);
}

TEST(Particles, CloseToWhatIsBehindThem_FadeOut)
{
	constexpr float size = 2.0f;
	constexpr float softness = 0.25f;
	ParticleTest test{};
	test.AddGlowingSquare({}, { .position = { 0.0f, 0.0f, -4.0f }, .scale = white * 8.0f });
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = test.AddTexture(1, 1, { { 255, 255, 255, 255 } }), .softness = softness });
	for (const float room : { 0.1f, 0.25f, 0.5f, 1.0f })
	{
		SCOPED_TRACE(room);
		const Pixel soft = test.RenderParticles({ { .position = { 0.0f, 0.0f, room - 4.0f }, .size = size, .emissive = white, .look = look } }).Middle();
		const Pixel hard = test.RenderParticles({ { .position = { 0.0f, 0.0f, room - 4.0f }, .size = size, .emissive = white, .look = test.full } }).Middle();

		ExpectNear(soft, test.RenderSky(white * std::min(room / (softness * size), 1.0f)), 1);
		ExpectNear(hard, test.RenderSky(white), 1);
	}
}

TEST(Particles, CloseToTheCamera_FadeOut)
{
	ParticleTest test{};
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = test.AddTexture(1, 1, { { 255, 255, 255, 255 } }), .softness = 0.5f });
	test.camera.near_plane = 0.1f;

	const Pixel pixel = test.RenderParticles({ { .position = { 0.0f, 0.0f, -0.35f }, .size = 1.0f, .emissive = white, .look = look } }).Middle();

	ExpectNear(pixel, test.RenderSky(white * 0.5f), 1);
}

TEST(Particles, UnderAUniformSky_HaveTheirShareOfItsColor)
{
	const lma::vec3 sky{ 0.2f, 0.4f, 0.6f };
	const lma::vec3 color{ 1.0f, 0.5f, 0.25f };
	ParticleTest test{};
	const Pixel opaque = test.RenderSky(sky * color);
	const Pixel half_opaque = test.RenderSky(sky * color * 0.5f + sky * 0.5f);
	test.scene.lighting.sky = l3d::Sky::Uniform(sky);
	const auto render_with_opacity = [&](float opacity) { return test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .size = 2.0f, .color = color, .opacity = opacity, .look = test.full } }); };

	const RenderedImage image = render_with_opacity(1.0f);

	ExpectNear(image.Middle(), opaque, 1);
	ExpectNear(image.At(-0.45f, 0.45f), opaque, 1);
	ExpectNear(render_with_opacity(0.5f).Middle(), half_opaque, 1);
}

/* The brightness goes from none on the dark side to twice the average, which is a quarter of what a matte surface that faces
   the sun has */
TEST(Particles, InTheSun_AreBrighterOnItsSide)
{
	constexpr float illuminance = 5.0f;
	const float corner_cosine = 1.0f / std::sqrt(3.0f);
	const auto get_brightness = [](float cosine) { return illuminance * (1.0f + cosine) / (4.0f * static_cast<float>(lma::pi)); };
	ParticleTest test{};
	const std::vector<l3d::Particle> particles = { { .position = { 0.0f, 0.0f, -2.0f }, .size = 2.0f, .look = test.full } };
	const auto render_with_sun = [&](const lma::vec3& direction)
	{
		test.scene.lighting.sun = { .direction = direction, .illuminance = white * illuminance };
		return test.RenderParticles(particles);
	};

	const Pixel from_the_camera = render_with_sun({ 0.0f, 0.0f, -1.0f }).Middle();
	const Pixel towards_the_camera = render_with_sun({ 0.0f, 0.0f, 1.0f }).Middle();
	const RenderedImage from_the_left = render_with_sun({ 1.0f, 0.0f, 0.0f });

	ExpectNear(from_the_camera, test.RenderSky(white * get_brightness(corner_cosine)), 1);
	ExpectNear(towards_the_camera, test.RenderSky(white * get_brightness(-corner_cosine)), 1);
	ExpectNear(from_the_left.Middle(), test.RenderSky(white * get_brightness(0.0f)), 1);
	EXPECT_GT(from_the_left.At(-0.45f, 0.0f).r, from_the_left.Middle().r + 20);
	EXPECT_LT(from_the_left.At(0.45f, 0.0f).r, from_the_left.Middle().r - 20);
}

TEST(Particles, InShadows_AreNotLit)
{
	ParticleTest test{};
	const l3d::MeshHandle square = AddSquare(test.scene);
	const l3d::MaterialHandle material = test.scene.AddMaterial({ .double_sided = true });
	const l3d::Transform between_them_and_the_light{ .position = { -1.0f, 1.0f, -3.0f }, .rotation = lma::quat::RotationX(quarter_turn), .scale = white * 0.5f };
	test.scene.AddInstance({ .mesh = square, .material = material, .transform = between_them_and_the_light.ToMatrix() });
	const auto create_particle = [](float x) { return l3d::Particle{ .position = { x, 0.0f, -3.0f }, .size = 0.6f }; };
	const std::vector<l3d::Particle> particles = { create_particle(-1.0f), create_particle(1.0f) };

	test.scene.lighting.sun = { .direction = { 0.0f, -1.0f, 0.0f }, .illuminance = white * 5.0f };
	const RenderedImage in_the_sun = test.RenderParticles(particles);
	test.scene.lighting.sun = no_light.sun;
	test.scene.AddLight(l3d::PointLight{ .position = { -1.0f, 3.0f, -3.0f }, .intensity = white * 50.0f, .range = 10.0f, .casts_shadows = true });
	const RenderedImage under_a_lamp = test.RenderParticles(particles);

	for (const RenderedImage& image : { in_the_sun, under_a_lamp })
	{
		ExpectNear(image.At(-0.33f, 0.0f), black, 0);
		EXPECT_GT(image.At(0.33f, 0.0f).r, 50);
	}
}

TEST(Particles, WithALampInTheMiddle_AreNotInfinitelyBright)
{
	constexpr float intensity = 2.0f;
	constexpr float half_size = 0.5f;
	ParticleTest test{};
	test.scene.AddLight(l3d::PointLight{ .position = { 0.0f, 0.0f, -2.0f }, .intensity = white * intensity, .range = 1000.0f });

	const Pixel pixel = test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .size = 2.0f * half_size, .look = test.full } }).Middle();

	/* All of the normals point away from the lamp */
	const float share = (1.0f - std::sqrt(2.0f / 3.0f)) / (4.0f * static_cast<float>(lma::pi));
	ExpectNear(pixel, test.RenderSky(white * (share * intensity / (half_size * half_size))), 1);
}

TEST(Particles, InFog_AreHiddenLikeOtherThings)
{
	const lma::vec3 emissive{ 0.7f, 0.5f, 0.1f };
	ParticleTest test{};
	test.scene.lighting.sky = l3d::Sky::Uniform({ 0.1f, 0.2f, 0.3f });
	test.scene.fog = l3d::Fog{ .visibility = 20.0f, .thickness = 1e6f };
	const auto render_with_opacity = [&](float opacity) { return test.RenderParticles({ { .position = { 0.0f, 0.0f, -5.0f }, .color = {}, .opacity = opacity, .emissive = emissive, .look = test.full } }).Middle(); };

	const Pixel opaque = render_with_opacity(1.0f);
	const Pixel only_glowing = render_with_opacity(0.0f);
	test.scene.SetParticles({});
	const Pixel fog = test.Render().Middle();
	const float transmittance = std::pow(0.02f, 5.0f / 20.0f);

	ExpectNear(fog, test.RenderSky({ 0.1f, 0.2f, 0.3f }), 1);
	const lma::vec3 seen_glow = emissive * transmittance;
	ExpectNear(opaque, test.RenderSky(seen_glow + lma::vec3{ 0.1f, 0.2f, 0.3f } * (1.0f - transmittance)), 1);
	ExpectNear(only_glowing, test.RenderSky(seen_glow + lma::vec3{ 0.1f, 0.2f, 0.3f }), 1);
}

TEST(Particles, WithTheirMiddleOutsideOfTheView_AreSeen)
{
	ParticleTest test{};
	const l3d::Particle large{ .position = { -2.8f, 0.0f, -2.0f }, .size = 2.0f, .emissive = white * 0.5f, .look = test.full };
	const l3d::Particle stretched{ .position = { 3.5f, 0.0f, -2.0f }, .size = 0.5f, .stretch = { 3.0f, 0.0f, 0.0f }, .emissive = white * 0.5f, .look = test.full };

	const RenderedImage image = test.RenderParticles({ large, stretched });

	ExpectNear(image.At(-0.95f, 0.0f), test.RenderSky(white * 0.5f), 0);
	ExpectNear(image.At(0.95f, 0.0f), test.RenderSky(white * 0.5f), 0);
	EXPECT_EQ(image.Middle(), black);
}

TEST(Particles, OfMoreThanFitInTheFirstBuffers_AreAllDrawn)
{
	constexpr int count = 5000;
	ParticleTest test{};
	std::vector<l3d::Particle> many(count, { .position = { 0.0f, 0.0f, -2.0f }, .opacity = 0.0f, .look = test.full });
	many.front().emissive = { 0.5f, 0.0f, 0.0f };
	many[count / 2].emissive = { 0.0f, 0.4f, 0.0f };
	many.back().emissive = { 0.0f, 0.0f, 0.3f };

	test.RenderParticles({ many.front() });
	const Pixel pixel = test.RenderParticles(many).Middle();
	const Pixel after_the_next_upload = test.Render().Middle();
	many.resize(4 * count, many[1]);
	const Pixel with_more = test.RenderParticles(many).Middle();

	ExpectNear(pixel, test.RenderSky({ 0.5f, 0.4f, 0.3f }), 1);
	EXPECT_EQ(after_the_next_upload, pixel);
	EXPECT_EQ(with_more, pixel);
}

TEST(Particles, SetParticles_ReplacesTheLastOnes)
{
	ParticleTest test{};
	const l3d::Particle left{ .position = { -1.0f, 0.0f, -2.0f }, .emissive = white, .look = test.full };
	const l3d::Particle right{ .position = { 1.0f, 0.0f, -2.0f }, .emissive = white, .look = test.full };

	test.RenderParticles({ left });
	const RenderedImage replaced = test.RenderParticles({ right });
	const RenderedImage none = test.RenderParticles({});

	EXPECT_EQ(replaced.At(-0.5f, 0.0f), black);
	EXPECT_NE(replaced.At(0.5f, 0.0f), black);
	EXPECT_EQ(none.At(0.5f, 0.0f), black);
}

TEST(Particles, SetParticles_ToNoneTwiceBeforeAnUpload_RemovesThem)
{
	ParticleTest test{};
	const Pixel with_particle = test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .emissive = white } }).Middle();

	test.scene.SetParticles({});
	test.scene.SetParticles({});

	EXPECT_NE(with_particle, black);
	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(Particles, OfTwoCamerasInOneCommandBuffer_AreSortedForEach)
{
	ParticleTest test{};
	const l3d::Particle red{ .position = { 0.0f, 0.0f, -2.0f }, .color = {}, .emissive = { 0.5f, 0.0f, 0.0f }, .look = test.full };
	const l3d::Particle green{ .position = { 0.0f, 0.0f, -3.0f }, .color = {}, .emissive = { 0.0f, 0.5f, 0.0f }, .look = test.full };
	test.scene.SetParticles(std::array{ red, green });
	const l3d::Camera from_behind{ .position = { 0.0f, 0.0f, -5.0f }, .rotation = lma::quat::RotationY(2.0f * quarter_turn) };
	lgx::RenderTarget first_target(test.ctx, RenderedImage::size, RenderedImage::size);
	lgx::RenderTarget second_target(test.ctx, RenderedImage::size, RenderedImage::size);

	lgx::CommandBuffer cmd_buf(test.ctx);
	test.scene.UploadChanges(test.ctx, cmd_buf);
	test.renderer.Render(cmd_buf, test.scene, test.camera, first_target.DefaultView());
	test.renderer.Render(cmd_buf, test.scene, from_behind, second_target.DefaultView());
	cmd_buf.Barrier(first_target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	cmd_buf.Barrier(second_target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(test.ctx, cmd_buf);

	ExpectNear(DownloadImage(test.ctx, first_target).Middle(), test.RenderSky({ 0.5f, 0.0f, 0.0f }), 0);
	ExpectNear(DownloadImage(test.ctx, second_target).Middle(), test.RenderSky({ 0.0f, 0.5f, 0.0f }), 0);
}

/* The usual blend with the last images would show only a small part of it, and leave more of them behind */
TEST(Particles, WithTemporalAntialiasing_AreAsBrightAsWithout_WhenTheyMove)
{
	ParticleTest test{};
	const Pixel background = test.RenderSky(white * 0.05f);
	const Pixel flake_pixel = test.RenderSky(white * 0.4f);
	test.scene.lighting.sky = l3d::Sky::Uniform(white * 0.05f);
	test.renderer.SetAntialiasing(test.ctx, l3d::Antialiasing::Temporal);

	for (int i = 0; i < 12; i++)
	{
		const float x = -1.5f + 0.25f * static_cast<float>(i);
		const l3d::Particle spark{ .position = { x, 0.5f, -2.0f }, .size = 0.15f, .opacity = 0.0f, .emissive = white * 30.0f, .look = test.full };
		const l3d::Particle flake{ .position = { x, -0.5f, -2.0f }, .size = 0.15f, .color = {}, .emissive = white * 0.4f, .look = test.full };
		const RenderedImage image = test.RenderParticles({ spark, flake });

		SCOPED_TRACE(i);
		EXPECT_GT(image.At(0.5f * x, 0.25f).r, 245);
		ExpectNear(image.At(0.5f * x, -0.25f), flake_pixel, 1);
		ExpectNear(image.At(0.5f * x - 0.125f, 0.25f), background, 1);
		ExpectNear(image.At(0.5f * x - 0.125f, -0.25f), background, 1);
	}
}

namespace
{
	constexpr int images_until_smooth = 16;

	/* With an edge that is smooth after some images */
	struct SmoothedParticleTest : ParticleTest
	{
		SmoothedParticleTest() { renderer.SetAntialiasing(ctx, l3d::Antialiasing::Temporal); }

		void AddEdge(float opacity) { AddGlowingSquare(white * 0.5f, { .position = { 0.0f, 0.0f, -2.0f }, .rotation = lma::quat::RotationZ(0.3f), .scale = white * 0.7f }, opacity); }

		RenderedImage RenderUntilSmooth()
		{
			for (int i = 1; i < images_until_smooth; i++)
			{
				Render();
			}
			return Render();
		}
	};

	void ExpectSameImage(const RenderedImage& actual, const RenderedImage& expected, int tolerance)
	{
		for (size_t i = 0; i < actual.pixels.size(); i++)
		{
			ExpectNear(actual.pixels[i], expected.pixels[i], tolerance);
		}
	}
}

TEST(Particles, WithTemporalAntialiasing_BehindOtherThings_LeaveThemSmooth)
{
	const auto render = [](const std::vector<l3d::Particle>& particles)
	{
		constexpr float nearly_opaque = 0.9999f;
		SmoothedParticleTest test{};
		test.AddEdge(nearly_opaque);
		test.AddGlowingSquare(white * 0.1f, { .position = { 0.0f, 0.0f, -3.0f }, .scale = white * 5.0f }, nearly_opaque);
		test.scene.SetParticles(particles);
		return test.RenderUntilSmooth();
	};

	const RenderedImage without_particle = render({});
	const RenderedImage with_particle = render({ { .position = { 0.0f, 0.0f, -4.0f }, .size = 20.0f, .emissive = white } });

	ExpectSameImage(with_particle, without_particle, 1);
}

TEST(Particles, WithTemporalAntialiasing_WhenTheyAreGone_LetTheImageGetSmoothAgain)
{
	SmoothedParticleTest test{};
	test.AddEdge(1.0f);
	const l3d::Particle in_the_corner{ .position = { 1.9f, 1.9f, -2.0f }, .size = 0.1f, .emissive = white, .look = test.full };
	l3d::Particle in_front_of_everything = in_the_corner;
	in_front_of_everything.position = { 0.0f, 0.0f, -1.0f };
	in_front_of_everything.size = 5.0f;

	test.scene.SetParticles({ &in_the_corner, 1 });
	const RenderedImage before = test.RenderUntilSmooth();
	for (int i = 0; i < 3; i++)
	{
		test.RenderUntilSmooth();
	}

	/* Together a whole number of rounds of how the camera is moved within a pixel */
	test.scene.SetParticles({ &in_front_of_everything, 1 });
	test.RenderUntilSmooth();
	test.scene.SetParticles({ &in_the_corner, 1 });
	test.RenderUntilSmooth();
	const RenderedImage after = test.RenderUntilSmooth();

	/* The first image after them starts from their color, which is then one of a few dozen in the average */
	constexpr int tolerance = 14;
	ExpectSameImage(after, before, tolerance);
}

TEST(Particles, WhenTheyAreGone_LeaveTheirLookAndTextureToBeRemoved)
{
	ParticleTest test{};
	const l3d::TextureHandle texture = test.AddTexture(1, 1, { { 255, 0, 0, 255 } });
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = texture });
	test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .look = look } });

	test.scene.SetParticles({});
	test.scene.RemoveParticleLook(look);
	test.scene.RemoveTexture(texture);

	EXPECT_FALSE(test.scene.Contains(look));
	EXPECT_FALSE(test.scene.Contains(texture));
	EXPECT_NE(test.RenderParticles({ { .position = { 0.0f, 0.0f, -2.0f }, .emissive = white } }).Middle(), black);
}

TEST(ParticlesDeathTest, RemovingWhatTheyUse_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::TextureHandle texture = test.scene.AddTexture(CreateImage(1, 1, { {} }), l3d::TextureContent::Color);
	const l3d::ParticleLookHandle look = test.scene.AddParticleLook({ .texture = texture });
	const l3d::ParticleLookHandle removed_look = test.scene.AddParticleLook({});
	test.scene.RemoveParticleLook(removed_look);
	test.scene.SetParticles(std::array{ l3d::Particle{ .look = look } });
	const std::array particles_with_removed_look = { l3d::Particle{ .look = removed_look } };

	EXPECT_DEATH(test.scene.RemoveTexture(texture), "still used by 1 particle looks");
	EXPECT_DEATH(test.scene.RemoveParticleLook(look), "still used by 1 particles");
	EXPECT_DEATH(test.scene.SetParticles(particles_with_removed_look), "The particle look is not in the scene");
}

TEST(ParticlesDeathTest, SetParticles_WithImpossibleValues_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.SetParticles(std::array{ l3d::Particle{ .size = -1.0f } }), "The size of a particle is negative");
	EXPECT_DEATH(test.scene.SetParticles(std::array{ l3d::Particle{ .opacity = -0.1f } }), "The opacity of a particle has to be from 0 to 1");
	EXPECT_DEATH(test.scene.SetParticles(std::array{ l3d::Particle{ .opacity = 1.1f } }), "The opacity of a particle has to be from 0 to 1");
}

TEST(ParticlesDeathTest, AddParticleLook_WithImpossibleValues_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.AddParticleLook({ .columns = 0 }), "A particle look needs at least one row and column");
	EXPECT_DEATH(test.scene.AddParticleLook({ .rows = 0 }), "A particle look needs at least one row and column");
	EXPECT_DEATH(test.scene.AddParticleLook({ .softness = -1.0f }), "The softness of a particle look is negative");
}

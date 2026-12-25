#pragma once
#include <gtest/gtest.h>
#include <lutra-3d/Camera.h>
#include <lutra-3d/PipelineCreation.h>
#include <lutra-3d/Renderer.h>
#include <lutra-3d/Scene.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Image.h>
#include <lutra-gfx/RenderTarget.h>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <ostream>
#include <utility>
#include <vector>

struct Pixel
{
	uint8_t r{};
	uint8_t g{};
	uint8_t b{};
	uint8_t a{};

	bool operator==(const Pixel&) const = default;
};

inline std::ostream& operator<<(std::ostream& stream, const Pixel& pixel)
{
	return stream << '(' << int(pixel.r) << ", " << int(pixel.g) << ", " << int(pixel.b) << ", " << int(pixel.a) << ')';
}

inline void ExpectNear(const Pixel& actual, const Pixel& expected, int tolerance)
{
	const bool is_near = std::abs(actual.r - expected.r) <= tolerance && std::abs(actual.g - expected.g) <= tolerance && std::abs(actual.b - expected.b) <= tolerance;
	EXPECT_TRUE(is_near) << actual << " is not close to " << expected;
}

/* A square image, which has an odd size so that there is a pixel in the middle */
class RenderedImage
{
public:
	static constexpr u32 size = 65;

	/* The position goes from -1 to 1, with y pointing up */
	Pixel At(float x, float y) const
	{
		const u32 column = static_cast<u32>((0.5f + 0.5f * x) * size);
		const u32 row = static_cast<u32>((0.5f - 0.5f * y) * size);
		return pixels[row * size + column];
	}

	Pixel Middle() const { return At(0.0f, 0.0f); }

	std::vector<Pixel> pixels{ std::vector<Pixel>(size * size) };
};

inline RenderedImage DownloadImage(lgx::GraphicsContext& ctx, lgx::RenderTarget& target)
{
	RenderedImage image{};
	lgx::Download(ctx, target, image.pixels.data());
	return image;
}

/* Uploads the changes of the scene and renders it once */
inline RenderedImage RenderImage(lgx::GraphicsContext& ctx, l3d::Renderer& renderer, l3d::Scene& scene, const l3d::Camera& camera)
{
	lgx::RenderTarget target(ctx, renderer.Width(), renderer.Height());

	lgx::CommandBuffer cmd_buf(ctx);
	scene.UploadChanges(ctx, cmd_buf);
	renderer.Render(cmd_buf, scene, camera, target.DefaultView());
	cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::TransferSrc);
	lgx::SubmitAndWait(ctx, cmd_buf);

	return DownloadImage(ctx, target);
}

/* For tests that do not render, since a renderer takes most of the time to set up */
struct SceneWithoutRenderer
{
	lgx::GraphicsContext ctx{ "Test context" };
	l3d::Scene scene{ ctx, l3d::PipelineCreation::OnFirstUse };
};

/* What a scene is rendered with in the tests. The camera is at the origin and looks along the negative z axis. To render
   many images, change the scene of one of these instead of using another for each, which takes much longer. */
struct SceneTest
{
	lgx::GraphicsContext ctx{ "Test context" };
	l3d::Renderer renderer{ ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8, l3d::PipelineCreation::OnFirstUse };
	l3d::Scene scene{ ctx, l3d::PipelineCreation::OnFirstUse };
	l3d::Camera camera{ .vertical_field_of_view = lma::Angle::FromDegrees(90.0f) };

	RenderedImage Render() { return RenderImage(ctx, renderer, scene, camera); }

	/* What a sky with this color looks like, with a camera that is behind everything in the scene and looks away from it */
	Pixel RenderSky(const lma::vec3& color)
	{
		const l3d::Camera away_from_the_scene{ .position = { 0.0f, 0.0f, 1000.0f }, .rotation = lma::quat::RotationY(static_cast<float>(lma::pi)) };
		const l3d::Camera camera_before = std::exchange(camera, away_from_the_scene);
		const l3d::Lighting lighting_before = std::exchange(scene.lighting, { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(color) });

		const Pixel pixel = Render().Middle();

		camera = camera_before;
		scene.lighting = lighting_before;
		return pixel;
	}
};

/* The pixels are in rows from the top left */
inline lgx::Image CreateImage(u32 width, u32 height, const std::vector<Pixel>& pixels)
{
	lgx::Image image(width, height);
	for (u32 i = 0; i < width * height; i++)
	{
		image.SetData(4 * i, static_cast<char>(pixels[i].r));
		image.SetData(4 * i + 1, static_cast<char>(pixels[i].g));
		image.SetData(4 * i + 2, static_cast<char>(pixels[i].b));
		image.SetData(4 * i + 3, static_cast<char>(pixels[i].a));
	}
	return image;
}

struct Square
{
	lma::vec3 normal{ 0.0f, 0.0f, 1.0f };

	/* How often a texture fits in each direction */
	float texture_repeats{ 1.0f };

	/* Whether every vertex follows a joint, which is the only one */
	bool has_joint{ false };
};

/* From -1 to 1, with the front towards positive z whatever the normal is */
inline l3d::MeshHandle AddSquare(l3d::Scene& scene, const Square& square = {})
{
	const float repeats = square.texture_repeats;
	const std::array<l3d::Vertex, 4> vertices = { {
		{ { -1.0f, -1.0f, 0.0f }, square.normal, { 0.0f, repeats } },
		{ { 1.0f, -1.0f, 0.0f }, square.normal, { repeats, repeats } },
		{ { 1.0f, 1.0f, 0.0f }, square.normal, { repeats, 0.0f } },
		{ { -1.0f, 1.0f, 0.0f }, square.normal, { 0.0f, 0.0f } },
	} };
	const std::array<u32, 6> indices = { 0, 1, 2, 0, 2, 3 };
	return square.has_joint ? scene.AddMesh(vertices, indices, std::array<l3d::JointWeights, 4>{}) : scene.AddMesh(vertices, indices);
}

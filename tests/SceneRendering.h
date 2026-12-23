#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/Renderer.h>
#include <lutra-3d/Scene.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <array>
#include <cstdint>
#include <ostream>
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

/* What a scene is rendered with in the tests. The camera is at the origin and looks along the negative z axis. */
struct SceneTest
{
	lgx::GraphicsContext ctx{ "Test context" };
	l3d::Renderer renderer{ ctx, RenderedImage::size, RenderedImage::size, lgx::TextureFormat::RGBA8 };
	l3d::Scene scene{ ctx };
	l3d::Camera camera{ .vertical_field_of_view = lma::Angle::FromDegrees(90.0f) };

	RenderedImage Render() { return RenderImage(ctx, renderer, scene, camera); }
};

/* A square from -1 to 1, with its front towards positive z */
inline l3d::MeshHandle AddSquare(l3d::Scene& scene)
{
	const lma::vec3 normal{ 0.0f, 0.0f, 1.0f };
	const std::array<l3d::Vertex, 4> vertices = { {
		{ .position = { -1.0f, -1.0f, 0.0f }, .normal = normal },
		{ .position = { 1.0f, -1.0f, 0.0f }, .normal = normal },
		{ .position = { 1.0f, 1.0f, 0.0f }, .normal = normal },
		{ .position = { -1.0f, 1.0f, 0.0f }, .normal = normal },
	} };
	const std::array<u32, 6> indices = { 0, 1, 2, 0, 2, 3 };
	return scene.AddMesh(vertices, indices);
}

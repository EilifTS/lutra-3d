#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* Blends each image with those before it, which are moved by less than a pixel from each other. That history has to be
	   started before the first Blend, and again for images of another size. */
	class TemporalAntialiasing
	{
	public:
		TemporalAntialiasing(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, PipelineCreation pipeline_creation);

		/* Both forget the images so far. The GPU has to be done with them. */
		void StartHistory(lgx::GraphicsContext& ctx, u32 width, u32 height);
		void RemoveHistory();

		/* How far to move the next image, from -0.5 to 0.5 pixels. A few of them after each other are spread evenly over a
		   pixel. The first is not moved, so that a single image is the same as without antialiasing. */
		lma::vec2 GetJitter() const;

		/* Whether the next image is blended with others */
		bool HasHistory() const { return history_length > 0; }

		/* The camera of the last image, or the one that is given if there is none */
		const Camera& GetPreviousCamera(const Camera& camera) const { return HasHistory() ? previous_camera : camera; }

		/* The indices of what the shader reads */
		struct Inputs
		{
			u32 light_texture{};
			u32 motion_texture{};
			u32 depth_texture{};
			u32 view_buffer{};
			u32 lighting_buffer{};
			u32 particle_share_texture{};
		};

		/* Adds an image to the history. Returns the index of the texture with the result, for shaders to read. */
		u32 Blend(lgx::CommandBuffer& cmd_buf, const Inputs& inputs, const Camera& camera);

	private:
		LazyGraphicsPipeline pipeline{};
		lgx::TextureFormat light_format{};

		/* The light of the last image after antialiasing, and that of the image before it, which the next one replaces */
		lgx::RenderTarget history{};
		lgx::RenderTarget older_history{};

		/* The number of images that the history is made of, and the camera of the last one */
		u32 history_length{};
		Camera previous_camera{};
	};
}

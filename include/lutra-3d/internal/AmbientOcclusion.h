#pragma once
#include <lutra-3d/Lighting.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d::gpu
{
	struct GeometryTextures;
}

namespace l3d
{
	/* Finds how much of the light from the sky is hidden by what is near each pixel */
	class AmbientOcclusion
	{
	public:
		AmbientOcclusion(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation);

		/* Has to be called before the first Render, and again for images of another size. The GPU has to be done with the
		   last ones. */
		void CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height);

		/* Returns the index of a texture with the shares of the light and of the reflections that are left, or gpu::no_texture
		   if the sky does not need one. The lighting buffer has the camera. Images with different shifts, from -0.5
		   to 0.5, look at different things around each pixel, so that their average is more exact. */
		u32 Render(lgx::CommandBuffer& cmd_buf, const gpu::GeometryTextures& textures, u32 lighting_buffer, const Sky& sky, const lma::vec2& pattern_shift);

	private:
		LazyGraphicsPipeline pipeline{};
		LazyGraphicsPipeline blur_pipeline{};
		lgx::RenderTarget noisy_occlusion{};
		lgx::RenderTarget occlusion{};
	};
}

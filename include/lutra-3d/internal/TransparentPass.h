#pragma once
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-3d/internal/ParticleBuffers.h>
#include <lutra-3d/internal/TransparentDraws.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-math/Types.h>

namespace l3d
{
	namespace gpu
	{
		struct GeometryConstants;
	}

	/* Draws what can be seen through and the particles over everything else, from back to front */
	class TransparentPass
	{
	public:
		TransparentPass(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, PipelineCreation pipeline_creation);

		/* Has to be called before the first Render, and again for images of another size. The GPU has to be done with the
		   last one. */
		void CreateRenderTarget(lgx::GraphicsContext& ctx, u32 width, u32 height);

		/* What the opaque things in the scene were drawn to. The depth is only read. */
		struct Targets
		{
			lgx::RenderTarget& light;
			lgx::DepthStencilBuffer& depth;
		};

		/* What is drawn. The draws have to be sorted, and their instances in the view picked. */
		struct Contents
		{
			TransparentDraws& draws;
			lgx::Buffer& mesh_indices;
			ParticleBuffers& particles;
		};

		/* The indices of what the shaders read */
		struct Inputs
		{
			const gpu::GeometryConstants& geometry;
			u32 lighting_buffer{};
			u32 light_buffer{};
			u32 light_count{};
			float exposure{};
		};

		void Render(lgx::CommandBuffer& cmd_buf, const Targets& targets, const Contents& contents, const Inputs& inputs);

		/* The index of a texture with how much of each pixel are particles. It is only drawn when there are any. */
		u32 ParticleShareTexture() { return particle_share.Index(); }

	private:
		LazyGraphicsPipeline back_pipeline{};
		LazyGraphicsPipeline front_pipeline{};
		LazyGraphicsPipeline particle_pipeline{};
		lgx::RenderTarget particle_share{};
	};
}

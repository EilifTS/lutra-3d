#pragma once
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d::gpu
{
	struct GeometryTextures;
}

namespace l3d
{
	/* Lets smooth surfaces reflect what else is in the image, by following the reflections across it */
	class ScreenReflections
	{
	public:
		ScreenReflections(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format, PipelineCreation pipeline_creation);

		/* Has to be called for images of another size. The GPU has to be done with the last one. */
		void RemoveTexture();

		/* The indices of what the shader reads */
		struct Inputs
		{
			u32 view_buffer{};
			u32 lighting_buffer{};
			u32 occlusion_texture{};

			/* How far away something can be to be reflected */
			float distance{};

			/* Of the water, relative to the camera. What is below it is not reflected. */
			float lowest_height{};

			/* For images that temporal antialiasing blends with those before. The shifts are different in each, from -0.5
			   to 0.5, so that the average of them is more exact. */
			bool has_history{};
			lma::vec2 pattern_shift{};
		};

		/* Replaces the skylight that the surfaces in the light reflect */
		void Render(lgx::CommandBuffer& cmd_buf, lgx::RenderTarget& light, const gpu::GeometryTextures& textures, const Inputs& inputs);

		/* A copy of the light without the reflections from the last Render, with mips that get blurrier */
		u32 BlurredLightTexture() const { return blurred_light.Index(); }

	private:
		/* Only created when it is needed, since it is large */
		void CreateMissingTexture(u32 width, u32 height);
		void BlurLight(lgx::CommandBuffer& cmd_buf, lgx::RenderTarget& light);

		lgx::GraphicsContext* ctx{};
		LazyComputePipeline blur_pipeline{};
		LazyGraphicsPipeline pipeline{};
		lgx::Texture blurred_light{};
	};
}

#pragma once
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/ComputePipeline.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Types.h>

namespace l3d
{
	/* Blurs an image as if its light was spread by a lens. Most of it stays close, and a little goes far. */
	class Bloom
	{
	public:
		explicit Bloom(lgx::GraphicsContext& ctx);

		/* Has to be called before the first Render, and again for images of another size. The GPU has to be done with the
		   last one. */
		void CreateTexture(lgx::GraphicsContext& ctx, u32 width, u32 height);

		/* Returns the index of a texture with the blurred light, which has half of the width and height of the image */
		u32 Render(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure);

	private:
		void MakeSmaller(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure);
		void AddBlurrierMips(lgx::CommandBuffer& cmd_buf);
		void DispatchForMip(lgx::CommandBuffer& cmd_buf, u32 mip);

		lgx::ComputePipeline downsample_pipeline{};
		lgx::ComputePipeline upsample_pipeline{};

		/* Every mip has half of the width and height of the one before it, and is blurrier */
		lgx::Texture blurred_light{};
	};
}

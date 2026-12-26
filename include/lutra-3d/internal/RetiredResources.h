#pragma once
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Texture.h>
#include <vector>

namespace l3d
{
	/* Buffers and textures that nothing uses anymore, except for the frames that the GPU is still working on */
	class RetiredResources
	{
	public:
		void Add(lgx::Buffer buffer);
		void Add(lgx::Texture texture);

		/* Waits for the GPU to finish if there are any. The command buffers that use them have to be submitted first. */
		void DestroyAll(lgx::GraphicsContext& ctx);

	private:
		std::vector<lgx::Buffer> buffers{};
		std::vector<lgx::Texture> textures{};
	};
}

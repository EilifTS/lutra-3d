#include <lutra-3d/internal/RetiredResources.h>
#include <utility>

namespace l3d
{
	void RetiredResources::Add(lgx::Buffer buffer)
	{
		buffers.push_back(std::move(buffer));
	}

	void RetiredResources::Add(lgx::Texture texture)
	{
		textures.push_back(std::move(texture));
	}

	void RetiredResources::DestroyAll(lgx::GraphicsContext& ctx)
	{
		if (buffers.empty() && textures.empty())
		{
			return;
		}

		ctx.WaitIdle();
		buffers.clear();
		textures.clear();
	}
}

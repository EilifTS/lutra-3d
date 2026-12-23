#include <lutra-3d/Renderer.h>

namespace l3d
{
	Renderer::Renderer(const lgx::Color& background_color) : background_color(background_color)
	{
	}

	void Renderer::Render(lgx::CommandBuffer& cmd_buf, lgx::TextureView color_target, u32 width, u32 height) const
	{
		cmd_buf.BeginRendering({
			.color_targets = { { .view = color_target, .clear_color = background_color } },
			.width = width,
			.height = height,
		});
		cmd_buf.EndRendering();
	}
}

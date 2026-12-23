#pragma once
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/CommonStructs.h>

namespace l3d
{
	class Renderer
	{
	public:
		explicit Renderer(const lgx::Color& background_color);

		/* Replaces the content of the color target. Barriers before and after are up to the caller, who should use
		   ResourceUsage::ColorAttachment for the target. */
		void Render(lgx::CommandBuffer& cmd_buf, lgx::TextureView color_target, u32 width, u32 height) const;

	private:
		lgx::Color background_color{};
	};
}

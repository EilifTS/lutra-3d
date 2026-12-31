#pragma once
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsPipeline.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Types.h>

namespace l3d
{
	/* One triangle that covers the whole target, for the vertex shader of FullscreenTriangle.hlsli. It has to be between
	   BeginRendering and EndRendering. */
	template <typename Constants>
	void DrawFullscreenTriangle(lgx::CommandBuffer& cmd_buf, lgx::GraphicsPipeline& pipeline, const Constants& constants)
	{
		cmd_buf.BindPipeline(pipeline);
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(3, 1);
	}

	/* Renders only that to a target */
	template <typename Constants>
	void DrawFullscreen(lgx::CommandBuffer& cmd_buf, lgx::GraphicsPipeline& pipeline, const Constants& constants, lgx::TextureView target, u32 width, u32 height)
	{
		cmd_buf.BeginRendering({
			.color_targets = { { .view = target } },
			.width = width,
			.height = height,
		});
		DrawFullscreenTriangle(cmd_buf, pipeline, constants);
		cmd_buf.EndRendering();
	}
}

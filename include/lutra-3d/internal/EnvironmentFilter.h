#pragma once
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/ComputePipeline.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/HdrImage.h>
#include <lutra-gfx/Texture.h>

namespace l3d
{
	/* The textures of gpu::Environment, which are empty until they are created */
	struct EnvironmentTextures
	{
		lgx::Texture panorama{};
		lgx::Texture reflections{};
		lgx::Texture diffuse{};
	};

	/* Finds the light that surfaces get from an image of everything around them, on the GPU */
	class EnvironmentFilter
	{
	public:
		explicit EnvironmentFilter(lgx::GraphicsContext& ctx);

		EnvironmentTextures CreateTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, const lgx::HdrImage& panorama);

	private:
		lgx::ComputePipeline reflections_pipeline{};
		lgx::ComputePipeline diffuse_pipeline{};
	};
}

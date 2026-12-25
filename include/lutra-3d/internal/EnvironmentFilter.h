#pragma once
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/CommandBuffer.h>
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
		EnvironmentFilter(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation);

		EnvironmentTextures CreateTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, const lgx::HdrImage& panorama);

	private:
		LazyComputePipeline reflections_pipeline{};
		LazyComputePipeline diffuse_pipeline{};
	};
}

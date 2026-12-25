#pragma once
#include <lutra-3d/PipelineCreation.h>
#include <lutra-gfx/CommonStructs.h>
#include <lutra-gfx/ComputePipeline.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/GraphicsPipeline.h>
#include <utility>

namespace l3d
{
	/* A pipeline that can be created when it is first used */
	template <typename Pipeline, typename PipelineInfo>
	class LazyPipeline
	{
	public:
		LazyPipeline() = default;

		LazyPipeline(lgx::GraphicsContext& ctx, PipelineInfo info, PipelineCreation creation)
			: ctx(&ctx)
			, info(std::move(info))
		{
			if (creation == PipelineCreation::AtOnce)
			{
				Get();
			}
		}

		Pipeline& Get()
		{
			const bool is_created = pipeline.internal != nullptr;
			if (!is_created)
			{
				pipeline = Pipeline(*ctx, info);
			}
			return pipeline;
		}

	private:
		lgx::GraphicsContext* ctx{};
		PipelineInfo info{};
		Pipeline pipeline{};
	};

	using LazyGraphicsPipeline = LazyPipeline<lgx::GraphicsPipeline, lgx::GraphicsPipelineInfo>;
	using LazyComputePipeline = LazyPipeline<lgx::ComputePipeline, lgx::ComputePipelineInfo>;
}

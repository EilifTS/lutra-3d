#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <vector>

namespace l3d
{
	/* Where the instances are in this image and in the last one. The GPU keeps both, and gets everything that changed in
	   one block, however spread out it is.

	   The instances have the indices that they have in the scene. */
	class InstanceTransforms
	{
	public:
		InstanceTransforms(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation);

		/* An instance that was removed can stay until another one gets its index. The offset is that of gpu::Instance. */
		void Add(u32 instance_index, const gpu::Transform& transform, u32 material_index, u32 previous_vertex_offset);
		void Set(u32 instance_index, const gpu::Transform& transform);

		/* Where it was last set to, which can be before the upload */
		const gpu::Transform& Get(u32 instance_index) const { return instances[instance_index].transform; }

		/* What was in this image until now becomes the last one */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const;
		void DestroyOutgrownBuffers();

		/* A gpu::Instance and a gpu::Transform for each instance, both used for ShaderRead */
		lgx::Buffer& Instances() { return instance_buffer.Current(); }
		lgx::Buffer& PreviousTransforms() { return previous_transform_buffer.Current(); }

	private:
		void CollectUpdates();

		/* As the GPU gets them, so that an upload only has to copy them */
		std::vector<gpu::InstanceUpdate> instances{};

		/* A bit for each instance. Those that changed the last time need an update even if they are still now, since they
		   are not where they were in the last image. */
		std::vector<u64> has_changed{};
		std::vector<u64> has_changed_last_time{};

		/* Only used by Upload, and kept to not allocate it each time */
		std::vector<gpu::InstanceUpdate> updates{};

		GrowingBuffer instance_buffer;
		GrowingBuffer previous_transform_buffer;
		GrowingBuffer update_buffer;

		LazyComputePipeline pipeline{};
	};
}

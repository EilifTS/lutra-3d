#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/DrawBuffers.h>
#include <lutra-3d/internal/InstanceDraws.h>
#include <lutra-3d/internal/InstanceTransforms.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The draws of what can be seen through. What is behind has to be drawn first, so every instance has a draw of its own, and
	   they are sorted for each camera. */
	class TransparentDraws
	{
	public:
		explicit TransparentDraws(lgx::GraphicsContext& ctx);

		/* Replaces all the instances. Their meshes are those that are given to Sort. */
		void Set(lgx::GraphicsContext& ctx, std::span<const InstanceDraws::Instance> transparent_instances);

		/* Orders the draws by how far the middle of each instance is from the camera, with the farthest first */
		void Sort(lgx::CommandBuffer& cmd_buf, std::span<const InstanceDraws::Mesh> meshes, const InstanceTransforms& transforms, const lma::vec3& camera_position);

		/* Draws of the same side of the triangles, which follow each other. The back of an instance that has one comes right
		   before its front, which is in the right order for most shapes without dents. */
		struct Range
		{
			bool is_back{};
			u32 first_draw{};
			u32 draw_count{};
		};
		const std::vector<Range>& Ranges() const { return ranges; }

		DrawBuffers& Buffers() { return buffers; }

		/* The number of instances that were picked for the last camera. Waits for the GPU. */
		u32 CountVisibleInstances(lgx::GraphicsContext& ctx);

	private:
		void AddDraw(u32 instance_index, const InstanceDraws::Mesh& mesh, bool is_back);

		std::vector<InstanceDraws::Instance> instances{};
		std::vector<Range> ranges{};

		/* Only used by Sort, and kept to not allocate memory for each */
		struct Distance
		{
			float squared{};
			u32 position_in_instances{};
		};
		std::vector<Distance> distances{};
		std::vector<gpu::Candidate> candidates{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		std::vector<gpu::Box> boxes{};

		DrawBuffers buffers;
	};
}

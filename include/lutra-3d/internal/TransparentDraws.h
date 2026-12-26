#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/DistanceSorting.h>
#include <lutra-3d/internal/DrawBuffers.h>
#include <lutra-3d/internal/InstanceDraws.h>
#include <lutra-3d/internal/InstanceTransforms.h>
#include <lutra-3d/internal/ParticleBuffers.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The draws of what can be seen through. What is behind has to be drawn first, so every instance has a draw of its own, and
	   they are sorted for each camera together with the particles. */
	class TransparentDraws
	{
	public:
		explicit TransparentDraws(lgx::GraphicsContext& ctx);

		/* Replaces all the instances. Their meshes are those that are given to Sort. */
		void Set(lgx::GraphicsContext& ctx, RetiredResources& retired, std::span<const InstanceDraws::Instance> transparent_instances);

		/* Orders everything by how far its middle is from the camera, with the farthest first */
		void Sort(lgx::CommandBuffer& cmd_buf, std::span<const InstanceDraws::Mesh> meshes, const InstanceTransforms& transforms, ParticleBuffers& particles, const gpu::View& camera_view);

		/* The back of an instance that has one comes right before its front, which is in the right order for most shapes without
		   dents */
		enum class Kind
		{
			Back,
			Front,
			Particle,
		};

		/* Draws of the same kind that follow each other, or particles in their order */
		struct Range
		{
			Kind kind{};
			u32 first{};
			u32 count{};
		};
		const std::vector<Range>& Ranges() const { return ranges; }

		/* Whether there are any in the view of the last camera */
		bool HasParticles() const { return !particle_order.empty(); }

		DrawBuffers& Buffers() { return buffers; }

		/* The number of instances that were picked for the last camera. Waits for the GPU. */
		u32 CountVisibleInstances(lgx::GraphicsContext& ctx);

	private:
		void AddDraw(u32 instance_index, const InstanceDraws::Mesh& mesh, Kind side);
		void AddToRange(Kind kind, u32 index);

		std::vector<InstanceDraws::Instance> instances{};
		std::vector<Range> ranges{};

		/* Only used by Sort, and kept to not allocate memory for each. In the positions of the distances, the instances come
		   first, and then the particles. */
		std::vector<Distance> distances{};
		std::vector<Distance> distance_scratch{};
		std::vector<u32> particle_order{};
		std::vector<gpu::Candidate> candidates{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		std::vector<gpu::Box> boxes{};

		DrawBuffers buffers;
	};
}

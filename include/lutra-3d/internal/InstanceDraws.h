#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/DrawBuffers.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-3d/internal/SurfaceType.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The draws of everything in a scene that is not transparent. Each draws every visible instance of one mesh with one type
	   of surface. The renderer picks those on the GPU, for one view after the other. */
	class InstanceDraws
	{
	public:
		explicit InstanceDraws(lgx::GraphicsContext& ctx);

		/* Where a mesh is in the vertex and index buffers, and the box around it */
		struct Mesh
		{
			u32 first_vertex{};
			u32 first_index{};
			u32 index_count{};
			gpu::Box box{};

			/* Without any instances yet */
			lgx::DrawIndexedArguments CreateArguments(u32 first_instance) const;
		};

		struct Instance
		{
			u32 instance_index{};

			/* In the meshes that are given with the instances */
			u32 mesh_index{};
			SurfaceType surface_type{};
		};

		/* Replaces all the draws */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, std::span<const Mesh> meshes, std::span<const Instance> instances);

		/* Replaces only the boxes of the draws. The meshes have to be those of the last Upload otherwise. */
		void UploadBoxes(lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes);

		/* The draws with the same type of surface, which follow each other */
		struct Range
		{
			SurfaceType surface_type{};
			u32 first_draw{};
			u32 draw_count{};
		};
		const std::vector<Range>& Ranges() const { return ranges; }

		DrawBuffers& Buffers() { return buffers; }

		/* The number of instances that were picked for the last view. Waits for the GPU. */
		u32 CountVisibleInstances(lgx::GraphicsContext& ctx);

	private:
		/* The instances of one mesh with one type of surface. Those without any have no draw. */
		struct Group
		{
			u32 instance_count{};
			u32 draw_index{};

			/* Where its next instance goes in the candidates */
			u32 next_candidate{};
		};

		void CreateDraws(std::span<const Mesh> meshes);
		void CollectBoxes(std::span<const Mesh> meshes);

		std::vector<Range> ranges{};
		std::vector<u32> mesh_index_by_draw{};

		/* Only used during an upload, and kept to not allocate memory for each */
		std::vector<Group> groups{};
		std::vector<gpu::Candidate> candidates{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		std::vector<gpu::Box> boxes{};

		DrawBuffers buffers;
	};
}

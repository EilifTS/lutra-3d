#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/SurfaceType.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The draws of a scene. Each draws every visible instance of one mesh with one type of surface. The renderer picks
	   those on the GPU, for one view after the other. */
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
		};

		struct Instance
		{
			u32 instance_index{};

			/* In the meshes that are given with the instances */
			u32 mesh_index{};
			SurfaceType surface_type{};
		};

		/* Replaces all the draws */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes, std::span<const Instance> instances);

		/* Replaces only the boxes of the draws. The meshes have to be those of the last Upload otherwise. */
		void UploadBoxes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes);

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const;
		void DestroyOutgrownBuffers();

		/* The draws with the same type of surface, which follow each other */
		struct Range
		{
			SurfaceType surface_type{};
			u32 first_draw{};
			u32 draw_count{};
		};
		const std::vector<Range>& Ranges() const { return ranges; }
		u32 DrawCount() const { return static_cast<u32>(mesh_index_by_draw.size()); }

		/* What the visible instances are picked from */
		lgx::Buffer& Candidates() { return candidate_buffer.Current(); }
		u32 CandidateCount() const { return candidate_count; }

		/* The box and arguments of each draw. The arguments have no instances yet. */
		lgx::Buffer& Boxes() { return box_buffer.Current(); }
		lgx::Buffer& EmptyArguments() { return empty_argument_buffer.Current(); }

		/* Written by the renderer. The indices of the visible instances of a draw start at its first instance. */
		lgx::Buffer& Arguments() { return argument_buffer.Current(); }
		lgx::Buffer& VisibleInstances() { return visible_instance_buffer.Current(); }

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

		std::vector<Range> ranges{};
		std::vector<u32> mesh_index_by_draw{};
		u32 candidate_count{};

		/* Only used during an upload, and kept to not allocate memory for each */
		std::vector<Group> groups{};
		std::vector<gpu::Candidate> candidates{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		std::vector<gpu::Box> boxes{};

		GrowingBuffer candidate_buffer;
		GrowingBuffer box_buffer;
		GrowingBuffer empty_argument_buffer;
		GrowingBuffer argument_buffer;
		GrowingBuffer visible_instance_buffer;
	};
}

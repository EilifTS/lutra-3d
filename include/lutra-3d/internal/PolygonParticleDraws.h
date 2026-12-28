#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/PolygonParticle.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-3d/internal/SlotMap.h>
#include <lutra-3d/internal/StoredObjects.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The polygon particles on the GPU, where those with the same mesh follow each other */
	class PolygonParticleDraws
	{
	public:
		explicit PolygonParticleDraws(lgx::GraphicsContext& ctx);

		/* Replaces all the particles */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, std::span<const PolygonParticle> particles, const SlotMap<MeshTag, StoredMesh>& meshes);

		/* All the particles with one mesh */
		struct Draw
		{
			u32 first_vertex{};
			u32 first_index{};
			u32 index_count{};
			u32 first_particle{};
			u32 particle_count{};
		};
		std::span<const Draw> Draws() const { return draws; }

		lgx::Buffer& Particles() { return particle_buffer.Current(); }

	private:
		void CreateDraws(std::span<const PolygonParticle> particles, const SlotMap<MeshTag, StoredMesh>& meshes);

		std::vector<Draw> draws{};
		GrowingBuffer particle_buffer;

		/* Only used by Upload, and kept to not allocate memory each time */
		std::vector<u32> particle_count_by_mesh{};
		std::vector<u32> next_particle_by_mesh{};
		std::vector<gpu::PolygonParticle> sorted_particles{};
	};
}

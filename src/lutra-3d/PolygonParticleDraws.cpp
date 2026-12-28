#include <lutra-3d/internal/PolygonParticleDraws.h>
#include <lutra-3d/internal/GpuConversions.h>

namespace l3d
{
	static constexpr u64 initial_particle_count = 1 << 10;

	PolygonParticleDraws::PolygonParticleDraws(lgx::GraphicsContext& ctx)
		: particle_buffer(ctx, initial_particle_count * sizeof(gpu::PolygonParticle), lgx::ResourceUsage::ShaderRead)
	{
	}

	void PolygonParticleDraws::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, std::span<const PolygonParticle> particles, const SlotMap<MeshTag, StoredMesh>& meshes)
	{
		CreateDraws(particles, meshes);

		sorted_particles.resize(particles.size());
		for (const PolygonParticle& particle : particles)
		{
			u32& next_particle = next_particle_by_mesh[particle.mesh.index];
			sorted_particles[next_particle] = CreateGpuPolygonParticle(particle);
			next_particle++;
		}

		const u64 size = sorted_particles.size() * sizeof(gpu::PolygonParticle);
		particle_buffer.Reserve(ctx, retired, size);
		particle_buffer.Replace(cmd_buf, sorted_particles.data(), size);
	}

	void PolygonParticleDraws::CreateDraws(std::span<const PolygonParticle> particles, const SlotMap<MeshTag, StoredMesh>& meshes)
	{
		particle_count_by_mesh.assign(meshes.SlotCount(), 0);
		for (const PolygonParticle& particle : particles)
		{
			particle_count_by_mesh[particle.mesh.index]++;
		}

		draws.clear();
		next_particle_by_mesh.resize(particle_count_by_mesh.size());
		u32 first_particle = 0;
		for (u32 mesh_index = 0; mesh_index < particle_count_by_mesh.size(); mesh_index++)
		{
			const u32 particle_count = particle_count_by_mesh[mesh_index];
			if (particle_count == 0)
			{
				continue;
			}

			const MeshBuffers::Mesh& mesh = meshes.Find(mesh_index)->geometry;
			draws.push_back({
				.first_vertex = static_cast<u32>(mesh.first_vertex),
				.first_index = static_cast<u32>(mesh.first_index),
				.index_count = mesh.index_count,
				.first_particle = first_particle,
				.particle_count = particle_count,
			});
			next_particle_by_mesh[mesh_index] = first_particle;
			first_particle += particle_count;
		}
	}
}

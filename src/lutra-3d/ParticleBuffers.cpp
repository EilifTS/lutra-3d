#include <lutra-3d/internal/ParticleBuffers.h>
#include <array>

#include "shaders/PushConstants.h"

namespace l3d
{
	static constexpr u64 initial_particle_count = 1 << 10;
	static constexpr u64 indices_size = gpu::particle_index_count * sizeof(u32);

	ParticleBuffers::ParticleBuffers(lgx::GraphicsContext& ctx)
		: particle_buffer(ctx, initial_particle_count * sizeof(gpu::Particle), lgx::ResourceUsage::ShaderRead)
		, index_buffer(ctx, initial_particle_count * indices_size, lgx::ResourceUsage::IndexRead)
	{
	}

	void ParticleBuffers::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const gpu::Particle> particles)
	{
		particle_buffer.Reserve(ctx, particles.size_bytes());
		index_buffer.Reserve(ctx, particles.size() * indices_size);
		particle_buffer.Replace(cmd_buf, particles.data(), particles.size_bytes());

		spheres.clear();
		for (const gpu::Particle& particle : particles)
		{
			constexpr float half_diagonal = 0.7072f;
			const float half_stretch = 0.5f * particle.stretch.Length();
			spheres.push_back({ .center = particle.position, .radius = half_diagonal * particle.size + half_stretch });
		}
	}

	void ParticleBuffers::UploadOrder(lgx::CommandBuffer& cmd_buf, std::span<const u32> particle_indices)
	{
		static constexpr std::array<u32, gpu::particle_index_count> corners = { 0, 1, 2, 2, 1, 3 };

		indices.clear();
		for (const u32 particle_index : particle_indices)
		{
			for (const u32 corner : corners)
			{
				indices.push_back(gpu::particle_corner_count * particle_index + corner);
			}
		}
		index_buffer.Replace(cmd_buf, indices.data(), indices.size() * sizeof(u32));
	}

	void ParticleBuffers::DestroyOutgrownBuffers()
	{
		particle_buffer.DestroyOutgrownBuffer();
		index_buffer.DestroyOutgrownBuffer();
	}
}

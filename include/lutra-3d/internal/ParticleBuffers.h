#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The particles on the GPU, in the order that they were given in. Each camera draws them in another order, which is in the
	   indices of their corners. */
	class ParticleBuffers
	{
	public:
		explicit ParticleBuffers(lgx::GraphicsContext& ctx);

		/* Replaces all the particles */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const gpu::Particle> particles);

		/* Around all of a particle */
		struct Sphere
		{
			lma::vec3 center{};
			float radius{};
		};
		std::span<const Sphere> Spheres() const { return spheres; }

		/* Makes the indices of these particles follow each other */
		void UploadOrder(lgx::CommandBuffer& cmd_buf, std::span<const u32> particle_indices);

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const { return particle_buffer.HasOutgrownBuffer() || index_buffer.HasOutgrownBuffer(); }
		void DestroyOutgrownBuffers();

		lgx::Buffer& Particles() { return particle_buffer.Current(); }
		lgx::Buffer& Indices() { return index_buffer.Current(); }

	private:
		std::vector<Sphere> spheres{};
		GrowingBuffer particle_buffer;
		GrowingBuffer index_buffer;

		/* Only used by UploadOrder, and kept to not allocate memory each time */
		std::vector<u32> indices{};
	};
}

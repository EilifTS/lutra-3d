#pragma once
#include <lutra-3d/Lighting.h>
#include <lutra-3d/Line.h>
#include <lutra-3d/Particle.h>
#include <lutra-3d/PolygonParticle.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-math/Matrix.h>
#include <lutra-math/Types.h>

namespace l3d
{
	/* What the program gives to a scene, as the shaders get it. Those that can be for a lot of things in every frame are
	   inline, which is faster. */

	inline gpu::Transform CreateGpuTransform(const lma::mat4& transform)
	{
		gpu::Transform gpu_transform{};
		for (int row = 0; row < 3; row++)
		{
			gpu_transform.rows[row] = { transform[4 * row], transform[4 * row + 1], transform[4 * row + 2], transform[4 * row + 3] };
		}
		return gpu_transform;
	}

	/* Values that can not be drawn stop the program */
	gpu::LocalLight CreateGpuLight(const PointLight& light);
	gpu::LocalLight CreateGpuLight(const SpotLight& light);

	/* The texture is that of the look, or no_texture. The values were checked when the particle was added to the scene. */
	inline gpu::Particle CreateGpuParticle(const Particle& particle, const ParticleLook& look, u32 texture_index)
	{
		return {
			.position = particle.position,
			.size = particle.size,
			.stretch = particle.stretch,
			.turn = particle.turn,
			.color = particle.color,
			.opacity = particle.opacity,
			.emissive = particle.emissive,
			.frame = particle.frame,
			.texture_index = texture_index,
			.columns = look.columns,
			.rows = look.rows,
			.softness = look.softness,
		};
	}

	inline gpu::Line CreateGpuLine(const Line& line)
	{
		return {
			.start = line.start,
			.end = line.end,
			.color = line.color,
		};
	}

	inline gpu::PolygonParticle CreateGpuPolygonParticle(const PolygonParticle& particle)
	{
		return {
			.position = particle.position,
			.size = particle.size,
			.rotation = particle.rotation.ToVector(),
			.color = particle.color,
			.emissive = particle.emissive,
			.motion = particle.motion,
		};
	}
}

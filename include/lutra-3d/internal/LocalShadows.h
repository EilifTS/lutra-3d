#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/SlotMap.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The shadow maps of the point lights and spot lights in a scene. A light looks in one direction if its cone is narrow
	   enough, and otherwise at each side of a cube around it. That does not depend on the camera. */
	class LocalShadows
	{
	public:
		explicit LocalShadows(lgx::GraphicsContext& ctx);

		/* Gives the changed lights the shadow maps that they need. Each index can only be there once. */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, const SlotMap<LightTag, gpu::LocalLight>& lights, std::span<const u32> changed_lights);

		/* As it was at the last upload */
		struct Light
		{
			lma::vec3 position{};
			float range{};

			/* None for a light without shadows, and for an index without a light */
			std::vector<lgx::DepthStencilBuffer> shadow_maps{};
		};

		/* By the index of the light */
		std::span<Light> Lights() { return lights; }

		/* The views of the shadow maps, starting at cube_side_count times the index of the light */
		u32 ViewBufferIndex() { return view_buffer.Current().Index(); }

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const { return view_buffer.HasOutgrownBuffer(); }
		void DestroyOutgrownBuffer() { view_buffer.DestroyOutgrownBuffer(); }

	private:
		void SetShadowMapCount(lgx::GraphicsContext& ctx, std::vector<lgx::DepthStencilBuffer>& shadow_maps, u32 count);

		std::vector<Light> lights{};
		GrowingBuffer view_buffer;

		/* Of lights that are gone. Others get them, since the GPU could still be using them. */
		std::vector<std::vector<lgx::DepthStencilBuffer>> free_cones{};
		std::vector<std::vector<lgx::DepthStencilBuffer>> free_cubes{};
	};
}

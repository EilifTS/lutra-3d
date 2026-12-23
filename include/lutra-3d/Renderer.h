#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/Scene.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/CommonStructs.h>
#include <lutra-gfx/ComputePipeline.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/GraphicsPipeline.h>
#include <lutra-gfx/RenderTarget.h>
#include <array>

namespace l3d
{
	/* Draws scenes with deferred shading. It can be used several times in a frame, for more scenes or cameras. */
	class Renderer
	{
	public:
		/* The size and format of the targets that Render gets. For a window they are the size of the frame and
		   GraphicsContext::SwapchainFormat. */
		Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format);

		/* Waits for the GPU to finish. Can not be called between Render and the submission of its command buffer. */
		void Resize(lgx::GraphicsContext& ctx, u32 width, u32 height);

		u32 Width() const { return light.Width(); }
		u32 Height() const { return light.Height(); }

		/* Replaces the content of the target with the scene as it was at its last UploadChanges, in sRGB colors. Barriers for
		   the target are up to the caller, who should use ResourceUsage::ColorAttachment for it. */
		void Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target);

	private:
		void CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height);

		void UploadView(lgx::CommandBuffer& cmd_buf, const Camera& camera, const Lighting& lighting);
		void PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void RenderLight(lgx::CommandBuffer& cmd_buf);
		void RenderTonemapped(lgx::CommandBuffer& cmd_buf, float exposure, lgx::TextureView target);

		lgx::ComputePipeline culling_pipeline{};

		/* One for each Scene::SurfaceType */
		std::array<lgx::GraphicsPipeline, Scene::SurfaceType::count> geometry_pipelines{};
		lgx::GraphicsPipeline lighting_pipeline{};
		lgx::GraphicsPipeline tonemapping_pipeline{};
		bool is_target_srgb{};

		lgx::Buffer view_buffer{};
		lgx::RenderTarget base_color_metallic{};
		lgx::RenderTarget normal_roughness_occlusion{};
		lgx::DepthStencilBuffer depth{};
		lgx::RenderTarget light{};
	};
}

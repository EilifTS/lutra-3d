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
#include <lutra-gfx/Texture.h>
#include <array>

namespace l3d
{
	enum class Antialiasing
	{
		None,

		/* Smooths edges and details by blending each image with those before it. It takes some images until they are smooth.
		   The renderer can then only be used for one scene and camera, once for each Scene::UploadChanges. */
		Temporal,
	};

	/* Draws scenes with deferred shading. Without antialiasing it can be used several times in a frame, for more scenes or
	   cameras. */
	class Renderer
	{
	public:
		/* The size and format of the targets that Render gets. For a window they are the size of the frame and
		   GraphicsContext::SwapchainFormat. */
		Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format);

		/* Waits for the GPU to finish. Can not be called between Render and the submission of its command buffer. */
		void Resize(lgx::GraphicsContext& ctx, u32 width, u32 height);

		/* There is none by default. Waits for the GPU to finish, like Resize. */
		void SetAntialiasing(lgx::GraphicsContext& ctx, Antialiasing value);

		u32 Width() const { return light.Width(); }
		u32 Height() const { return light.Height(); }

		/* Replaces the content of the target with the scene as it was at its last UploadChanges, in sRGB colors. Barriers for
		   the target are up to the caller, who should use ResourceUsage::ColorAttachment for it. */
		void Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target);

	private:
		/* The shadow maps, which each cover a larger area around the camera than the one before */
		static constexpr u32 cascade_count = 4;

		void CreateSkyWeights(lgx::GraphicsContext& ctx);
		void CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height);
		void CreateHistory(lgx::GraphicsContext& ctx, u32 width, u32 height);

		void UploadViews(lgx::CommandBuffer& cmd_buf, const Camera& camera, const Sun& sun, const Sky& sky);

		/* The camera is the first view, and the shadow maps are those after it */
		void PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 view_index);
		void DrawVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 view_index);
		void RenderShadowMap(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 cascade);
		void RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void RenderSunAndSky(lgx::CommandBuffer& cmd_buf);
		void RenderLocalLights(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void BlendWithHistory(lgx::CommandBuffer& cmd_buf, const Camera& camera);
		void RenderTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure, lgx::TextureView target);

		lgx::ComputePipeline culling_pipeline{};

		/* One for each Scene::SurfaceType */
		std::array<lgx::GraphicsPipeline, Scene::SurfaceType::count> geometry_pipelines{};
		lgx::GraphicsPipeline shadow_pipeline{};
		lgx::GraphicsPipeline cutout_shadow_pipeline{};
		lgx::GraphicsPipeline lighting_pipeline{};
		lgx::GraphicsPipeline local_light_pipeline{};
		lgx::GraphicsPipeline temporal_antialiasing_pipeline{};
		lgx::GraphicsPipeline tonemapping_pipeline{};
		bool is_target_srgb{};

		lgx::Buffer view_buffer{};
		lgx::Buffer lighting_buffer{};
		lgx::Texture sky_weights{};
		std::array<lgx::DepthStencilBuffer, cascade_count> shadow_maps{};
		lgx::RenderTarget base_color_metallic{};
		lgx::RenderTarget normal_roughness_occlusion{};
		lgx::RenderTarget motion{};
		lgx::DepthStencilBuffer depth{};
		lgx::RenderTarget light{};

		/* The light of the last image after antialiasing, and that of the image before it, which the next one replaces. They
		   only exist with temporal antialiasing. */
		Antialiasing antialiasing{ Antialiasing::None };
		lgx::RenderTarget history{};
		lgx::RenderTarget older_history{};

		/* The number of images that the history is made of, and the camera of the last one */
		u32 history_length{};
		Camera previous_camera{};
	};
}

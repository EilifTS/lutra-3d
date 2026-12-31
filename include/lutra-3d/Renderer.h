#pragma once
#include <lutra-3d/Camera.h>
#include <lutra-3d/PipelineCreation.h>
#include <lutra-3d/Scene.h>
#include <lutra-3d/internal/AmbientOcclusion.h>
#include <lutra-3d/internal/Bloom.h>
#include <lutra-3d/internal/DrawBuffers.h>
#include <lutra-3d/internal/LazyPipeline.h>
#include <lutra-3d/internal/ScreenReflections.h>
#include <lutra-3d/internal/ShadowMaps.h>
#include <lutra-3d/internal/SurfaceType.h>
#include <lutra-3d/internal/TemporalAntialiasing.h>
#include <lutra-3d/internal/TransparentPass.h>
#include <lutra-3d/internal/WaterSurface.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/CommonStructs.h>
#include <lutra-gfx/DepthStencilBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <lutra-gfx/Texture.h>
#include <array>

namespace l3d
{
	namespace gpu
	{
		struct GeometryConstants;
		struct GeometryTextures;
	}

	enum class Antialiasing
	{
		None,

		/* Smooths edges and details by blending each image with those before it. It takes some images until they are smooth.
		   The renderer can then only be used for one scene and camera, once for each Scene::UploadChanges. */
		Temporal,
	};

	/* Draws scenes with deferred shading, and then the water, the fog, the particles and what is transparent in them, and the
	   lines. Without antialiasing it can be used several times in a frame, for more scenes or cameras. */
	class Renderer
	{
	public:
		/* The size and format of the targets that Render gets. For a window they are the size of the frame and
		   GraphicsContext::SwapchainFormat. */
		Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format, PipelineCreation pipeline_creation = PipelineCreation::AtOnce);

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
		void CreateSkyWeights(lgx::GraphicsContext& ctx);
		void CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height);
		void CreateHistory(lgx::GraphicsContext& ctx, u32 width, u32 height);

		void UploadViews(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera);
		void UploadWind(lgx::CommandBuffer& cmd_buf, const Wind& wind);

		/* What instances are drawn for */
		struct DrawnView
		{
			enum class Source
			{
				Camera,
				Sun,
				LocalLight,
			};
			Source source{};
			u32 buffer{};
			u32 index{};
		};
		DrawnView GetCameraView() const;

		/* Without the offset of the antialiasing */
		gpu::View CreateStillView(const Camera& camera) const;
		void PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, DrawBuffers& draws, const DrawnView& view);
		gpu::GeometryConstants GetGeometryConstants(Scene& scene, DrawBuffers& draws, const DrawnView& view);
		lgx::GraphicsPipeline& GetPipeline(DrawnView::Source source, const SurfaceType& surface_type);
		void DrawVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, const DrawnView& view);
		lgx::GraphicsPipeline& GetPolygonParticlePipeline(DrawnView::Source source);
		void DrawPolygonParticles(lgx::CommandBuffer& cmd_buf, Scene& scene, const DrawnView& view);

		void RenderSunShadows(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void RenderLocalShadows(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera);
		void RenderShadowMap(lgx::CommandBuffer& cmd_buf, Scene& scene, lgx::DepthStencilBuffer& shadow_map, const DrawnView& view);
		void RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene);
		gpu::GeometryTextures GetGeometryTextures() const;

		/* The occlusion texture is what AmbientOcclusion::Render returns */
		void RenderSunAndSky(lgx::CommandBuffer& cmd_buf, u32 occlusion_texture);
		void RenderLocalLights(lgx::CommandBuffer& cmd_buf, Scene& scene);
		void RenderReflections(lgx::CommandBuffer& cmd_buf, const Scene& scene, const lma::vec3& camera_position, u32 occlusion_texture);
		void RenderWater(lgx::CommandBuffer& cmd_buf, Scene& scene, const lma::vec3& camera_position);
		void RenderFog(lgx::CommandBuffer& cmd_buf, const Scene& scene);
		void RenderTransparent(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera);

		/* What is drawn to the target itself, which is the image and then the lines */
		void RenderToTarget(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, u32 light_texture, lgx::TextureView target);
		void DrawTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, u32 bloom_texture, const Camera& camera);
		void DrawLines(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera);

		LazyComputePipeline culling_pipeline{};

		/* One for each SurfaceType that is not transparent */
		std::array<LazyGraphicsPipeline, SurfaceType::count> geometry_pipelines{};
		LazyGraphicsPipeline polygon_particle_pipeline{};
		LazyGraphicsPipeline lighting_pipeline{};
		LazyGraphicsPipeline local_light_pipeline{};
		LazyGraphicsPipeline fog_pipeline{};
		LazyGraphicsPipeline tonemapping_pipeline{};
		LazyGraphicsPipeline line_pipeline{};
		bool is_target_srgb{};

		lgx::Buffer view_buffer{};
		lgx::Buffer wind_buffer{};
		gpu::Wind wind_of_last_image{};
		lgx::Buffer lighting_buffer{};
		lgx::Texture sky_weights{};
		lgx::RenderTarget base_color_metallic{};
		lgx::RenderTarget normal_roughness_occlusion{};
		lgx::RenderTarget motion{};
		lgx::DepthStencilBuffer depth{};
		lgx::RenderTarget light{};

		ShadowMaps shadow_maps;
		AmbientOcclusion ambient_occlusion;
		ScreenReflections screen_reflections;
		WaterSurface water_surface;
		TransparentPass transparent_pass;

		/* Only has a history with temporal antialiasing */
		TemporalAntialiasing temporal_antialiasing;
		Bloom bloom;
		Antialiasing antialiasing{ Antialiasing::None };
	};
}

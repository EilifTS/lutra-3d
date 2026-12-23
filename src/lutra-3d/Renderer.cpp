#include <lutra-3d/Renderer.h>
#include <algorithm>

#include "FullscreenTriangle.h"
#include "GeometryConstants.h"
#include "shaders/Culling.cs.h"
#include "shaders/Geometry.ps.h"
#include "shaders/Geometry.vs.h"
#include "shaders/GeometryCutout.ps.h"
#include "shaders/Lighting.ps.h"
#include "shaders/Lighting.vs.h"
#include "shaders/LocalLights.ps.h"
#include "shaders/LocalLights.vs.h"
#include "shaders/SkyWeights.cs.h"
#include "shaders/Tonemapping.ps.h"
#include "shaders/Tonemapping.vs.h"

namespace l3d
{
	static constexpr lgx::TextureFormat base_color_metallic_format = lgx::TextureFormat::RGBA8Srgb;
	static constexpr lgx::TextureFormat normal_roughness_occlusion_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat motion_format = lgx::TextureFormat::RG16Float;
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;

	/* As in Scene.hlsli */
	static constexpr u32 camera_view = 0;
	static constexpr u32 first_cascade_view = 1;
	static constexpr u32 previous_camera_view = 5;
	static constexpr u32 view_count = 6;

	/* As in Sky.hlsli */
	static constexpr u32 sky_weights_width = 64;
	static constexpr u32 sky_weights_height = 16;

	/* As laid out in LightingParameters.hlsli */
	struct GpuLighting
	{
		lma::vec3 ray_forward{};
		float near_plane{};
		lma::vec4 ray_right{};
		lma::vec4 ray_down{};
		lma::vec3 direction_to_sun{};
		float shadow_distance{};
		lma::vec3 sun_illuminance{};
		u32 sky_weights_texture{};
		lma::vec4 sky_zenith{};
		lma::vec4 sky_horizon{};
		lma::vec4 sky_ground{};
		std::array<u32, ShadowMaps::cascade_count> shadow_maps{};
		std::array<float, ShadowMaps::cascade_count> shadow_texel_sizes{};
	};
	static_assert(sizeof(GpuLighting) == 160);

	struct CullingConstants
	{
		u32 view_buffer{};
		u32 view_index{};
		u32 plane_count{};
		u32 instance_buffer{};
		u32 candidate_buffer{};
		u32 draw_box_buffer{};
		u32 draw_arguments_buffer{};
		u32 visible_instance_buffer{};
		u32 candidate_count{};
	};

	/* As laid out in LitSurface.hlsli */
	struct GeometryTextures
	{
		u32 base_color_metallic{};
		u32 normal_roughness_occlusion{};
		u32 depth{};
	};

	struct LightingConstants
	{
		GeometryTextures textures{};
		u32 view_buffer{};
		u32 lighting_buffer{};
	};

	struct LocalLightConstants
	{
		GeometryTextures textures{};
		u32 view_buffer{};
		u32 lighting_buffer{};
		u32 light_buffer{};
	};

	struct TonemappingConstants
	{
		u32 light_texture{};
		float exposure{};
		u32 is_target_srgb{};
	};

	static lgx::GraphicsPipeline create_geometry_pipeline(lgx::GraphicsContext& ctx, bool is_cutout, bool is_double_sided)
	{
		lgx::GraphicsPipelineInfo info{
			.vs_code = Geometry_vs,
			.ps_code = Geometry_ps,
			.ds_info = { .depth_enabled = true },
			.cull_back_faces = !is_double_sided,
			.color_formats = { base_color_metallic_format, normal_roughness_occlusion_format, light_format, motion_format },
			.push_constant_size = sizeof(GeometryConstants),
		};
		if (is_cutout)
		{
			info.ps_code = GeometryCutout_ps;
		}
		return lgx::GraphicsPipeline(ctx, info);
	}

	Renderer::Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format)
		: culling_pipeline(ctx, {
			.cs_code = Culling_cs,
			.push_constant_size = sizeof(CullingConstants),
		})
		, lighting_pipeline(ctx, {
			.vs_code = Lighting_vs,
			.ps_code = Lighting_ps,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(LightingConstants),
		})
		, local_light_pipeline(ctx, {
			.vs_code = LocalLights_vs,
			.ps_code = LocalLights_ps,
			.ds_info = { .depth_enabled = true, .depth_test = lgx::DepthTest::FurtherOrEqual, .depth_write_enabled = false },
			.cull_back_faces = true,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(LocalLightConstants),
		})
		, tonemapping_pipeline(ctx, {
			.vs_code = Tonemapping_vs,
			.ps_code = Tonemapping_ps,
			.color_formats = { target_format },
			.push_constant_size = sizeof(TonemappingConstants),
		})
		, is_target_srgb(target_format == lgx::TextureFormat::RGBA8Srgb)
		, view_buffer(ctx, view_count * sizeof(GpuView), lgx::BufferType::StorageBuffer)
		, lighting_buffer(ctx, sizeof(GpuLighting), lgx::BufferType::StorageBuffer)
		, shadow_maps(ctx)
		, temporal_antialiasing(ctx, light_format)
	{
		for (const bool is_cutout : { false, true })
		{
			for (const bool is_double_sided : { false, true })
			{
				const Scene::SurfaceType type{ .is_cutout = is_cutout, .is_double_sided = is_double_sided };
				geometry_pipelines[type.Index()] = create_geometry_pipeline(ctx, is_cutout, is_double_sided);
			}
		}

		CreateSkyWeights(ctx);
		CreateRenderTargets(ctx, width, height);
	}

	void Renderer::CreateSkyWeights(lgx::GraphicsContext& ctx)
	{
		sky_weights = lgx::Texture(ctx, {
			.width = sky_weights_width,
			.height = sky_weights_height,
			.format = lgx::TextureFormat::RGBA16Float,
			.storage = true,
		});
		const u32 image_index = sky_weights.StorageIndex();
		lgx::ComputePipeline pipeline(ctx, { .cs_code = SkyWeights_cs, .push_constant_size = sizeof(image_index) });

		constexpr u32 group_size = 8;
		lgx::CommandBuffer cmd_buf(ctx);
		cmd_buf.BindPipeline(pipeline);
		cmd_buf.PushConstants(&image_index, sizeof(image_index));
		cmd_buf.Dispatch(sky_weights_width / group_size, sky_weights_height / group_size, 1);
		cmd_buf.Barrier(sky_weights, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
		lgx::SubmitAndWait(ctx, cmd_buf);
	}

	void Renderer::Resize(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		ctx.WaitIdle();
		CreateRenderTargets(ctx, width, height);
	}

	void Renderer::SetAntialiasing(lgx::GraphicsContext& ctx, Antialiasing value)
	{
		ctx.WaitIdle();
		antialiasing = value;
		CreateHistory(ctx, Width(), Height());
	}

	void Renderer::CreateHistory(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		if (antialiasing == Antialiasing::Temporal)
		{
			temporal_antialiasing.StartHistory(ctx, width, height);
		}
		else
		{
			temporal_antialiasing.RemoveHistory();
		}
	}

	void Renderer::CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		base_color_metallic = lgx::RenderTarget(ctx, width, height, base_color_metallic_format);
		normal_roughness_occlusion = lgx::RenderTarget(ctx, width, height, normal_roughness_occlusion_format);
		depth = lgx::DepthStencilBuffer(ctx, width, height, lgx::DepthStencilFormat::D32);
		motion = lgx::RenderTarget(ctx, width, height, motion_format);
		light = lgx::RenderTarget(ctx, width, height, light_format);
		CreateHistory(ctx, width, height);
	}

	void Renderer::Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target)
	{
		const Sun& sun = scene.lighting.sun;
		UploadViews(cmd_buf, camera, sun, scene.lighting.sky);

		const bool has_sunlight = sun.illuminance.x() > 0.0f || sun.illuminance.y() > 0.0f || sun.illuminance.z() > 0.0f;
		if (has_sunlight && sun.shadow_distance > 0.0f)
		{
			for (u32 cascade = 0; cascade < ShadowMaps::cascade_count; cascade++)
			{
				const u32 view_index = first_cascade_view + cascade;
				PickVisibleInstances(cmd_buf, scene, view_index);
				shadow_maps.BeginRendering(cmd_buf, cascade);
				DrawVisibleInstances(cmd_buf, scene, view_index);
				shadow_maps.EndRendering(cmd_buf, cascade);
			}
		}

		PickVisibleInstances(cmd_buf, scene, camera_view);
		RenderGeometry(cmd_buf, scene);
		RenderSunAndSky(cmd_buf);
		RenderLocalLights(cmd_buf, scene);
		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);

		u32 light_texture = light.Index();
		if (antialiasing == Antialiasing::Temporal)
		{
			const TemporalAntialiasing::Inputs inputs{
				.light_texture = light_texture,
				.motion_texture = motion.Index(),
				.depth_texture = depth.Index(),
				.view_buffer = view_buffer.Index(),
				.lighting_buffer = lighting_buffer.Index(),
			};
			light_texture = temporal_antialiasing.Blend(cmd_buf, inputs, camera);
		}
		RenderTonemapped(cmd_buf, light_texture, camera.exposure, target);
	}

	void Renderer::UploadViews(lgx::CommandBuffer& cmd_buf, const Camera& camera, const Sun& sun, const Sky& sky)
	{
		const float aspect_ratio = static_cast<float>(Width()) / static_cast<float>(Height());
		const CameraRays rays = GetCameraRays(camera, aspect_ratio);
		const lma::vec3 direction_to_sun = -sun.direction.GetNormalized();

		const lma::vec2 jitter = temporal_antialiasing.GetJitter();
		const lma::vec2 offset{ 2.0f * jitter.x() / static_cast<float>(Width()), 2.0f * jitter.y() / static_cast<float>(Height()) };
		const ShadowMaps::Cascades cascades = ShadowMaps::CreateCascades(camera, rays, direction_to_sun, sun.shadow_distance);
		const GpuLighting lighting{
			.ray_forward = rays.forward - rays.right * offset.x() - rays.down * offset.y(),
			.near_plane = camera.near_plane,
			.ray_right = { rays.right, 0.0f },
			.ray_down = { rays.down, 0.0f },
			.direction_to_sun = direction_to_sun,
			.shadow_distance = sun.shadow_distance,
			.sun_illuminance = sun.illuminance,
			.sky_weights_texture = sky_weights.Index(),
			.sky_zenith = { sky.zenith, 0.0f },
			.sky_horizon = { sky.horizon, 0.0f },
			.sky_ground = { sky.ground, 0.0f },
			.shadow_maps = shadow_maps.GetIndices(),
			.shadow_texel_sizes = cascades.texel_sizes,
		};

		static_assert(view_count == previous_camera_view + 1 && previous_camera_view == first_cascade_view + ShadowMaps::cascade_count);
		std::array<GpuView, view_count> views{};
		views[camera_view] = CreateCameraView(camera, rays, offset);
		std::ranges::copy(cascades.views, views.begin() + first_cascade_view);
		const Camera& previous_camera = temporal_antialiasing.GetPreviousCamera(camera);
		views[previous_camera_view] = CreateCameraView(previous_camera, GetCameraRays(previous_camera, aspect_ratio), offset);

		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.Barrier(lighting_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(views.data(), sizeof(views), view_buffer);
		cmd_buf.ScheduleUpload(&lighting, sizeof(lighting), lighting_buffer);
		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(lighting_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 view_index)
	{
		if (scene.candidate_count == 0)
		{
			return;
		}

		lgx::Buffer& draw_arguments = scene.draw_arguments_buffer.Current();
		lgx::Buffer& visible_instances = scene.visible_instance_buffer.Current();
		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::IndirectRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.CopyBuffer(scene.empty_draw_arguments_buffer.Current(), draw_arguments, scene.draw_count * sizeof(lgx::DrawIndexedArguments));
		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ComputeReadWrite);
		cmd_buf.Barrier(visible_instances, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);

		/* What is nearer to the sun than the area of a shadow map still casts shadows on it */
		constexpr u32 all_planes = 6;
		constexpr u32 all_but_the_near_plane = 5;
		const CullingConstants constants{
			.view_buffer = view_buffer.Index(),
			.view_index = view_index,
			.plane_count = view_index == camera_view ? all_planes : all_but_the_near_plane,
			.instance_buffer = scene.instance_buffer.Current().Index(),
			.candidate_buffer = scene.candidate_buffer.Current().Index(),
			.draw_box_buffer = scene.draw_box_buffer.Current().Index(),
			.draw_arguments_buffer = draw_arguments.Index(),
			.visible_instance_buffer = visible_instances.Index(),
			.candidate_count = scene.candidate_count,
		};
		constexpr u32 group_size = 64;
		cmd_buf.BindPipeline(culling_pipeline);
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch((scene.candidate_count + group_size - 1) / group_size, 1, 1);

		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::ComputeReadWrite, lgx::ResourceUsage::IndirectRead);
		cmd_buf.Barrier(visible_instances, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::DrawVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 view_index)
	{
		cmd_buf.BindIndexBuffer(scene.index_buffer.Current(), lgx::IndexFormat::U32);
		const GeometryConstants constants{
			.view_buffer = view_buffer.Index(),
			.view_index = view_index,
			.vertex_buffer = scene.vertex_buffer.Current().Index(),
			.material_buffer = scene.material_buffer.Current().Index(),
			.instance_buffer = scene.instance_buffer.Current().Index(),
			.previous_transform_buffer = scene.previous_transform_buffer.Current().Index(),
			.visible_instance_buffer = scene.visible_instance_buffer.Current().Index(),
		};

		for (const Scene::DrawRange& range : scene.draw_ranges)
		{
			cmd_buf.BindPipeline(view_index == camera_view ? geometry_pipelines[range.surface_type.Index()] : shadow_maps.GetPipeline(range.surface_type.is_cutout));
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.DrawIndexedIndirect(scene.draw_arguments_buffer.Current(), range.draw_count, range.first_draw * sizeof(lgx::DrawIndexedArguments));
		}
	}

	void Renderer::RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(motion, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::DepthRead, lgx::ResourceUsage::DepthAttachment);

		cmd_buf.BeginRendering({
			.color_targets = {
				{ .view = base_color_metallic.DefaultView(), .clear_color = lgx::Color{} },
				{ .view = normal_roughness_occlusion.DefaultView(), .clear_color = lgx::Color{} },
				{ .view = light.DefaultView(), .clear_color = lgx::Color{} },
				{ .view = motion.DefaultView(), .clear_color = lgx::Color{} },
			},
			.depth_target = { .view = depth.DefaultView(), .clear_depth = 0.0f },
			.width = Width(),
			.height = Height(),
		});
		DrawVisibleInstances(cmd_buf, scene, camera_view);
		cmd_buf.EndRendering();

		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(motion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::DepthRead);
	}

	static GeometryTextures get_indices(const lgx::RenderTarget& base_color_metallic, const lgx::RenderTarget& normal_roughness_occlusion, const lgx::DepthStencilBuffer& depth)
	{
		return {
			.base_color_metallic = base_color_metallic.Index(),
			.normal_roughness_occlusion = normal_roughness_occlusion.Index(),
			.depth = depth.Index(),
		};
	}

	void Renderer::RenderSunAndSky(lgx::CommandBuffer& cmd_buf)
	{
		const LightingConstants constants{
			.textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, lighting_pipeline, constants, light.DefaultView(), Width(), Height());
	}

	void Renderer::RenderLocalLights(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		if (scene.light_count == 0)
		{
			return;
		}

		const LocalLightConstants constants{
			.textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
		};

		/* The same counts as in LocalLights.hlsl */
		constexpr u32 ring_count = 5;
		constexpr u32 side_count = 12;
		constexpr u32 vertices_per_square = 6;

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = light.DefaultView() } },
			.depth_target = { .view = depth.DefaultView(), .is_read_only = true },
			.width = Width(),
			.height = Height(),
		});
		cmd_buf.BindPipeline(local_light_pipeline);
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(ring_count * side_count * vertices_per_square, scene.light_count);
		cmd_buf.EndRendering();
	}

	void Renderer::RenderTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure, lgx::TextureView target)
	{
		const TonemappingConstants constants{
			.light_texture = light_texture,
			.exposure = exposure,
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};
		DrawFullscreen(cmd_buf, tonemapping_pipeline, constants, target, Width(), Height());
	}
}

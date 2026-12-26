#include <lutra-3d/Renderer.h>
#include <lutra-3d/internal/FatalError.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

#include "FullscreenTriangle.h"
#include "shaders/Culling.cs.h"
#include "shaders/Fog.ps.h"
#include "shaders/Fog.vs.h"
#include "shaders/Geometry.ps.h"
#include "shaders/Geometry.vs.h"
#include "shaders/GeometryCutout.ps.h"
#include "shaders/Lighting.ps.h"
#include "shaders/Lighting.vs.h"
#include "shaders/LocalLights.ps.h"
#include "shaders/LocalLights.vs.h"
#include "shaders/Particles.ps.h"
#include "shaders/Particles.vs.h"
#include "shaders/PushConstants.h"
#include "shaders/SkyWeights.cs.h"
#include "shaders/Tonemapping.ps.h"
#include "shaders/Tonemapping.vs.h"
#include "shaders/Transparent.ps.h"
#include "shaders/Transparent.vs.h"
#include "shaders/TransparentBack.ps.h"

namespace l3d
{
	static constexpr lgx::TextureFormat base_color_metallic_format = lgx::TextureFormat::RGBA8Srgb;
	static constexpr lgx::TextureFormat normal_roughness_occlusion_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat motion_format = lgx::TextureFormat::RG16Float;
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat particle_share_format = lgx::TextureFormat::R8Unorm;

	static lgx::GraphicsPipelineInfo get_geometry_pipeline_info(const SurfaceType& type)
	{
		lgx::GraphicsPipelineInfo info{
			.vs_code = Geometry_vs,
			.ps_code = Geometry_ps,
			.ds_info = { .depth_enabled = true },
			.cull_back_faces = !type.is_double_sided,
			.color_formats = { base_color_metallic_format, normal_roughness_occlusion_format, light_format, motion_format },
			.push_constant_size = sizeof(gpu::GeometryConstants),
		};
		if (type.is_cutout)
		{
			info.ps_code = GeometryCutout_ps;
		}
		return info;
	}

	static lgx::GraphicsPipelineInfo get_transparent_pipeline_info(bool is_back)
	{
		lgx::GraphicsPipelineInfo info{
			.vs_code = Transparent_vs,
			.ps_code = Transparent_ps,
			.ds_info = { .depth_enabled = true, .depth_write_enabled = false },
			.cull_back_faces = true,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format, particle_share_format },
			.push_constant_size = sizeof(gpu::TransparentConstants),
		};
		if (is_back)
		{
			/* A pipeline can only leave out the backs of triangles, so this shader does it with the fronts */
			info.ps_code = TransparentBack_ps;
			info.cull_back_faces = false;
		}
		return info;
	}

	Renderer::Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format, PipelineCreation pipeline_creation)
		: culling_pipeline(ctx, {
			.cs_code = Culling_cs,
			.push_constant_size = sizeof(gpu::CullingConstants),
		}, pipeline_creation)
		, lighting_pipeline(ctx, {
			.vs_code = Lighting_vs,
			.ps_code = Lighting_ps,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(gpu::LightingConstants),
		}, pipeline_creation)
		, local_light_pipeline(ctx, {
			.vs_code = LocalLights_vs,
			.ps_code = LocalLights_ps,
			.ds_info = { .depth_enabled = true, .depth_test = lgx::DepthTest::FurtherOrEqual, .depth_write_enabled = false },
			.cull_back_faces = true,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(gpu::LocalLightConstants),
		}, pipeline_creation)
		, fog_pipeline(ctx, {
			.vs_code = Fog_vs,
			.ps_code = Fog_ps,
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format },
			.push_constant_size = sizeof(gpu::FogConstants),
		}, pipeline_creation)
		, transparent_back_pipeline(ctx, get_transparent_pipeline_info(true), pipeline_creation)
		, transparent_front_pipeline(ctx, get_transparent_pipeline_info(false), pipeline_creation)
		, particle_pipeline(ctx, {
			.vs_code = Particles_vs,
			.ps_code = Particles_ps,
			.ds_info = { .depth_enabled = true, .depth_write_enabled = false },
			.blend_mode = lgx::BlendMode::PremultipliedAlpha,
			.color_formats = { light_format, particle_share_format },
			.push_constant_size = sizeof(gpu::ParticleConstants),
		}, pipeline_creation)
		, tonemapping_pipeline(ctx, {
			.vs_code = Tonemapping_vs,
			.ps_code = Tonemapping_ps,
			.color_formats = { target_format },
			.push_constant_size = sizeof(gpu::TonemappingConstants),
		}, pipeline_creation)
		, is_target_srgb(target_format == lgx::TextureFormat::RGBA8Srgb)
		, view_buffer(ctx, gpu::view_count * sizeof(gpu::View), lgx::BufferType::StorageBuffer)
		, lighting_buffer(ctx, sizeof(gpu::LightingParameters), lgx::BufferType::StorageBuffer)
		, shadow_maps(ctx, pipeline_creation)
		, ambient_occlusion(ctx, pipeline_creation)
		, water_surface(ctx, light_format, motion_format, pipeline_creation)
		, temporal_antialiasing(ctx, light_format, pipeline_creation)
		, bloom(ctx, pipeline_creation)
	{
		for (const bool is_cutout : { false, true })
		{
			for (const bool is_double_sided : { false, true })
			{
				const SurfaceType type{ .is_cutout = is_cutout, .is_double_sided = is_double_sided };
				geometry_pipelines[type.Index()] = LazyGraphicsPipeline(ctx, get_geometry_pipeline_info(type), pipeline_creation);
			}
		}

		CreateSkyWeights(ctx);
		CreateRenderTargets(ctx, width, height);
	}

	void Renderer::CreateSkyWeights(lgx::GraphicsContext& ctx)
	{
		sky_weights = lgx::Texture(ctx, {
			.width = gpu::sky_weights_width,
			.height = gpu::sky_weights_height,
			.format = lgx::TextureFormat::RGBA16Float,
			.storage = true,
		});
		const gpu::SkyWeightsConstants constants{ .sky_weights_image = sky_weights.StorageIndex() };
		lgx::ComputePipeline pipeline(ctx, { .cs_code = SkyWeights_cs, .push_constant_size = sizeof(constants) });

		lgx::CommandBuffer cmd_buf(ctx);
		cmd_buf.BindPipeline(pipeline);
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch(gpu::sky_weights_width / gpu::sky_weights_group_size, gpu::sky_weights_height / gpu::sky_weights_group_size, 1);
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
		particle_share = lgx::RenderTarget(ctx, width, height, particle_share_format);
		ambient_occlusion.CreateRenderTargets(ctx, width, height);
		water_surface.RemoveRenderTargets();
		bloom.CreateTexture(ctx, width, height);
		CreateHistory(ctx, width, height);
	}

	void Renderer::Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target)
	{
		UploadViews(cmd_buf, scene, camera);
		RenderSunShadows(cmd_buf, scene);
		RenderLocalShadows(cmd_buf, scene, camera);

		PickVisibleInstances(cmd_buf, scene, scene.draws.Buffers(), GetCameraView());
		RenderGeometry(cmd_buf, scene);
		RenderSunAndSky(cmd_buf, scene.lighting.sky);
		RenderLocalLights(cmd_buf, scene);
		RenderWater(cmd_buf, scene, camera.position);
		RenderFog(cmd_buf, scene);
		RenderTransparent(cmd_buf, scene, camera);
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
				.particle_share_texture = scene.transparent_draws.HasParticles() ? particle_share.Index() : gpu::no_texture,
			};
			light_texture = temporal_antialiasing.Blend(cmd_buf, inputs, camera);
		}
		RenderTonemapped(cmd_buf, light_texture, camera, target);
	}

	static gpu::Fog create_gpu_fog(const std::optional<Fog>& fog, const lma::vec3& camera_position)
	{
		if (!fog)
		{
			return {};
		}

		Require(fog->visibility > 0.0f && fog->thickness > 0.0f, "The visibility and thickness of fog have to be more than 0");
		constexpr float light_left_at_visibility = 0.02f;
		return {
			.color = fog->color,
			.density = -std::log(light_left_at_visibility) / fog->visibility,
			.camera_height = (camera_position.y() - fog->height) / fog->thickness,
			.inverse_thickness = 1.0f / fog->thickness,
		};
	}

	void Renderer::UploadViews(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera)
	{
		const Sun& sun = scene.lighting.sun;
		const Sky& sky = scene.lighting.sky;
		const float aspect_ratio = static_cast<float>(Width()) / static_cast<float>(Height());
		const CameraRays rays = GetCameraRays(camera, aspect_ratio);
		const lma::vec3 direction_to_sun = -sun.direction.GetNormalized();

		const lma::vec2 jitter = temporal_antialiasing.GetJitter();
		const lma::vec2 offset{ 2.0f * jitter.x() / static_cast<float>(Width()), 2.0f * jitter.y() / static_cast<float>(Height()) };
		const ShadowMaps::Cascades cascades = ShadowMaps::CreateCascades(camera, rays, direction_to_sun, sun.shadow_distance);
		const gpu::LightingParameters lighting{
			.ray_forward = rays.forward - rays.right * offset.x() - rays.down * offset.y(),
			.near_plane = camera.near_plane,
			.ray_right = rays.right,
			.ray_down = rays.down,
			.light_view_buffer = scene.local_shadows.ViewBufferIndex(),
			.direction_to_sun = direction_to_sun,
			.shadow_distance = sun.shadow_distance,
			.sun_illuminance = sun.illuminance,
			.sky_weights_texture = sky_weights.Index(),
			.sky = { .zenith = sky.zenith, .horizon = sky.horizon, .ground = sky.ground },
			.environment = scene.CreateGpuEnvironment(),
			.fog = create_gpu_fog(scene.fog, camera.position),
			.shadow_maps = shadow_maps.GetIndices(),
			.shadow_texel_sizes = cascades.texel_sizes,
		};

		std::array<gpu::View, gpu::view_count> views{};
		views[gpu::camera_view] = CreateCameraView(camera, rays, offset);
		std::ranges::copy(cascades.views, views.begin() + gpu::first_cascade_view);
		const Camera& previous_camera = temporal_antialiasing.GetPreviousCamera(camera);
		views[gpu::previous_camera_view] = CreateCameraView(previous_camera, GetCameraRays(previous_camera, aspect_ratio), offset);

		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.Barrier(lighting_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(views.data(), sizeof(views), view_buffer);
		cmd_buf.ScheduleUpload(&lighting, sizeof(lighting), lighting_buffer);
		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(lighting_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::RenderSunShadows(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		const Sun& sun = scene.lighting.sun;
		const bool has_sunlight = sun.illuminance.x() > 0.0f || sun.illuminance.y() > 0.0f || sun.illuminance.z() > 0.0f;
		if (!has_sunlight || sun.shadow_distance <= 0.0f)
		{
			return;
		}

		for (u32 cascade = 0; cascade < gpu::cascade_count; cascade++)
		{
			const DrawnView view{ .source = DrawnView::Source::Sun, .buffer = view_buffer.Index(), .index = gpu::first_cascade_view + cascade };
			RenderShadowMap(cmd_buf, scene, shadow_maps.GetCascade(cascade), view);
		}
	}

	void Renderer::RenderLocalShadows(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera)
	{
		const gpu::View camera_view = CreateStillView(camera);
		const std::span<LocalShadows::Light> lights = scene.local_shadows.Lights();
		for (u32 light_index = 0; light_index < lights.size(); light_index++)
		{
			LocalShadows::Light& light = lights[light_index];
			if (light.shadow_maps.empty() || !MayBeInView(camera_view, light.position, light.range))
			{
				continue;
			}

			for (u32 side = 0; side < light.shadow_maps.size(); side++)
			{
				const DrawnView view{
					.source = DrawnView::Source::LocalLight,
					.buffer = scene.local_shadows.ViewBufferIndex(),
					.index = light_index * gpu::cube_side_count + side,
				};
				RenderShadowMap(cmd_buf, scene, light.shadow_maps[side], view);
			}
		}
	}

	void Renderer::RenderShadowMap(lgx::CommandBuffer& cmd_buf, Scene& scene, lgx::DepthStencilBuffer& shadow_map, const DrawnView& view)
	{
		PickVisibleInstances(cmd_buf, scene, scene.draws.Buffers(), view);

		cmd_buf.Barrier(shadow_map, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::DepthAttachment);
		cmd_buf.BeginRendering({
			.depth_target = { .view = shadow_map.DefaultView(), .clear_depth = 0.0f },
			.width = shadow_map.Width(),
			.height = shadow_map.Height(),
		});
		DrawVisibleInstances(cmd_buf, scene, view);
		cmd_buf.EndRendering();
		cmd_buf.Barrier(shadow_map, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::ShaderRead);
	}

	Renderer::DrawnView Renderer::GetCameraView() const
	{
		return { .source = DrawnView::Source::Camera, .buffer = view_buffer.Index(), .index = gpu::camera_view };
	}

	gpu::View Renderer::CreateStillView(const Camera& camera) const
	{
		const float aspect_ratio = static_cast<float>(Width()) / static_cast<float>(Height());
		return CreateCameraView(camera, GetCameraRays(camera, aspect_ratio), {});
	}

	void Renderer::PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, DrawBuffers& draws, const DrawnView& view)
	{
		if (draws.CandidateCount() == 0)
		{
			return;
		}

		lgx::Buffer& draw_arguments = draws.Arguments();
		lgx::Buffer& visible_instances = draws.VisibleInstances();
		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::IndirectRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.CopyBuffer(draws.EmptyArguments(), draw_arguments, draws.DrawCount() * sizeof(lgx::DrawIndexedArguments));
		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ComputeReadWrite);
		cmd_buf.Barrier(visible_instances, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);

		/* What is nearer to the sun than the area of a shadow map still casts shadows on it */
		constexpr u32 all_planes = 6;
		constexpr u32 all_but_the_near_plane = 5;
		const gpu::CullingConstants constants{
			.view_buffer = view.buffer,
			.view_index = view.index,
			.plane_count = view.source == DrawnView::Source::Sun ? all_but_the_near_plane : all_planes,
			.instance_buffer = scene.instance_transforms.Instances().Index(),
			.candidate_buffer = draws.Candidates().Index(),
			.draw_box_buffer = draws.Boxes().Index(),
			.draw_arguments_buffer = draw_arguments.Index(),
			.visible_instance_buffer = visible_instances.Index(),
			.candidate_count = draws.CandidateCount(),
		};
		cmd_buf.BindPipeline(culling_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch((draws.CandidateCount() + gpu::culling_group_size - 1) / gpu::culling_group_size, 1, 1);

		cmd_buf.Barrier(draw_arguments, lgx::ResourceUsage::ComputeReadWrite, lgx::ResourceUsage::IndirectRead);
		cmd_buf.Barrier(visible_instances, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
	}

	gpu::GeometryConstants Renderer::GetGeometryConstants(Scene& scene, DrawBuffers& draws, const DrawnView& view)
	{
		return {
			.view_buffer = view.buffer,
			.view_index = view.index,
			.position_buffer = scene.mesh_buffers.Positions().Index(),
			.attribute_buffer = scene.mesh_buffers.Attributes().Index(),
			.material_buffer = scene.material_buffer.Current().Index(),
			.instance_buffer = scene.instance_transforms.Instances().Index(),
			.previous_transform_buffer = scene.instance_transforms.PreviousTransforms().Index(),
			.visible_instance_buffer = draws.VisibleInstances().Index(),
		};
	}

	lgx::GraphicsPipeline& Renderer::GetPipeline(DrawnView::Source source, const SurfaceType& surface_type)
	{
		switch (source)
		{
		case DrawnView::Source::Sun:
			return shadow_maps.GetSunPipeline(surface_type.is_cutout);
		case DrawnView::Source::LocalLight:
			return shadow_maps.GetLocalLightPipeline(surface_type.is_cutout);
		default:
			return geometry_pipelines[surface_type.Index()].Get();
		}
	}

	void Renderer::DrawVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene, const DrawnView& view)
	{
		cmd_buf.BindIndexBuffer(scene.mesh_buffers.Indices(), lgx::IndexFormat::U32);
		const gpu::GeometryConstants constants = GetGeometryConstants(scene, scene.draws.Buffers(), view);

		for (const InstanceDraws::Range& range : scene.draws.Ranges())
		{
			cmd_buf.BindPipeline(GetPipeline(view.source, range.surface_type));
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.DrawIndexedIndirect(scene.draws.Buffers().Arguments(), range.draw_count, range.first_draw * sizeof(lgx::DrawIndexedArguments));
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
		DrawVisibleInstances(cmd_buf, scene, GetCameraView());
		cmd_buf.EndRendering();

		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(motion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::DepthRead);
	}

	static gpu::GeometryTextures get_indices(const lgx::RenderTarget& base_color_metallic, const lgx::RenderTarget& normal_roughness_occlusion, const lgx::DepthStencilBuffer& depth)
	{
		return {
			.base_color_metallic = base_color_metallic.Index(),
			.normal_roughness_occlusion = normal_roughness_occlusion.Index(),
			.depth = depth.Index(),
		};
	}

	void Renderer::RenderSunAndSky(lgx::CommandBuffer& cmd_buf, const Sky& sky)
	{
		const gpu::GeometryTextures textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth);
		const gpu::LightingConstants constants{
			.textures = textures,
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.occlusion_texture = ambient_occlusion.Render(cmd_buf, textures, lighting_buffer.Index(), sky, temporal_antialiasing.GetJitter()),
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, lighting_pipeline.Get(), constants, light.DefaultView(), Width(), Height());
	}

	void Renderer::RenderLocalLights(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		if (scene.light_count == 0)
		{
			return;
		}

		const gpu::LocalLightConstants constants{
			.textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = light.DefaultView() } },
			.depth_target = { .view = depth.DefaultView(), .is_read_only = true },
			.width = Width(),
			.height = Height(),
		});
		cmd_buf.BindPipeline(local_light_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(gpu::light_shape_vertex_count, scene.light_count);
		cmd_buf.EndRendering();
	}

	void Renderer::RenderWater(lgx::CommandBuffer& cmd_buf, Scene& scene, const lma::vec3& camera_position)
	{
		if (!scene.water)
		{
			return;
		}

		const WaterSurface::Targets targets{ .light = light, .motion = motion, .depth = depth };
		const WaterSurface::Inputs inputs{
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
			.light_count = scene.light_count,
			.jitter = temporal_antialiasing.GetJitter(),
		};
		water_surface.Render(cmd_buf, *scene.water, camera_position, targets, inputs);
	}

	void Renderer::RenderFog(lgx::CommandBuffer& cmd_buf, const Scene& scene)
	{
		if (!scene.fog)
		{
			return;
		}

		const gpu::FogConstants constants{
			.textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth),
			.lighting_buffer = lighting_buffer.Index(),
		};
		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, fog_pipeline.Get(), constants, light.DefaultView(), Width(), Height());
	}

	void Renderer::RenderTransparent(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera)
	{
		scene.transparent_draws.Sort(cmd_buf, scene.drawn_instances.Meshes(), scene.instance_transforms, scene.particle_buffers, CreateStillView(camera));
		if (scene.transparent_draws.Ranges().empty())
		{
			return;
		}

		DrawBuffers& draws = scene.transparent_draws.Buffers();
		PickVisibleInstances(cmd_buf, scene, draws, GetCameraView());
		const gpu::TransparentConstants constants{
			.geometry = GetGeometryConstants(scene, draws, GetCameraView()),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
			.light_count = scene.light_count,
		};
		const gpu::ParticleConstants particle_constants{
			.particle_buffer = scene.particle_buffers.Particles().Index(),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
			.light_count = scene.light_count,
			.depth_texture = depth.Index(),
			.exposure = camera.exposure,
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(particle_share, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.BeginRendering({
			.color_targets = { { .view = light.DefaultView() }, { .view = particle_share.DefaultView(), .clear_color = lgx::Color{} } },
			.depth_target = { .view = depth.DefaultView(), .is_read_only = true },
			.width = Width(),
			.height = Height(),
		});
		for (const TransparentDraws::Range& range : scene.transparent_draws.Ranges())
		{
			if (range.kind == TransparentDraws::Kind::Particle)
			{
				cmd_buf.BindPipeline(particle_pipeline.Get());
				cmd_buf.PushConstants(&particle_constants, sizeof(particle_constants));
				cmd_buf.BindIndexBuffer(scene.particle_buffers.Indices(), lgx::IndexFormat::U32);
				cmd_buf.DrawIndexed(gpu::particle_index_count * range.count, 1, gpu::particle_index_count * range.first);
				continue;
			}
			cmd_buf.BindPipeline(range.kind == TransparentDraws::Kind::Back ? transparent_back_pipeline.Get() : transparent_front_pipeline.Get());
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.BindIndexBuffer(scene.mesh_buffers.Indices(), lgx::IndexFormat::U32);
			cmd_buf.DrawIndexedIndirect(draws.Arguments(), range.count, range.first * sizeof(lgx::DrawIndexedArguments));
		}
		cmd_buf.EndRendering();
		cmd_buf.Barrier(particle_share, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::RenderTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, const Camera& camera, lgx::TextureView target)
	{
		const gpu::TonemappingConstants constants{
			.light_texture = light_texture,
			.bloom_texture = camera.bloom > 0.0f ? bloom.Render(cmd_buf, light_texture, camera.exposure) : gpu::no_texture,
			.bloom = camera.bloom,
			.exposure = camera.exposure,
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};
		DrawFullscreen(cmd_buf, tonemapping_pipeline.Get(), constants, target, Width(), Height());
	}
}

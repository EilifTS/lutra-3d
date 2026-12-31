#include <lutra-3d/Renderer.h>
#include <lutra-3d/internal/FatalError.h>
#include <lutra-gfx/GpuTimer.h>
#include <algorithm>
#include <cmath>
#include <limits>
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
#include "shaders/Lines.ps.h"
#include "shaders/Lines.vs.h"
#include "shaders/LocalLights.ps.h"
#include "shaders/LocalLights.vs.h"
#include "shaders/PolygonParticles.ps.h"
#include "shaders/PolygonParticles.vs.h"
#include "shaders/PushConstants.h"
#include "shaders/SkyWeights.cs.h"
#include "shaders/Tonemapping.ps.h"
#include "shaders/Tonemapping.vs.h"

namespace l3d
{
	static constexpr lgx::TextureFormat base_color_metallic_format = lgx::TextureFormat::RGBA8Srgb;
	static constexpr lgx::TextureFormat normal_roughness_occlusion_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat motion_format = lgx::TextureFormat::RG16Float;
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;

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

	static lgx::GraphicsPipelineInfo get_polygon_particle_pipeline_info()
	{
		lgx::GraphicsPipelineInfo info = get_geometry_pipeline_info({ .is_double_sided = true });
		info.vs_code = PolygonParticles_vs;
		info.ps_code = PolygonParticles_ps;
		info.push_constant_size = sizeof(gpu::PolygonParticleConstants);
		return info;
	}

	Renderer::Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format, PipelineCreation pipeline_creation)
		: culling_pipeline(ctx, {
			.cs_code = Culling_cs,
			.push_constant_size = sizeof(gpu::CullingConstants),
		}, pipeline_creation)
		, polygon_particle_pipeline(ctx, get_polygon_particle_pipeline_info(), pipeline_creation)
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
		, tonemapping_pipeline(ctx, {
			.vs_code = Tonemapping_vs,
			.ps_code = Tonemapping_ps,
			.color_formats = { target_format },
			.push_constant_size = sizeof(gpu::TonemappingConstants),
		}, pipeline_creation)
		, line_pipeline(ctx, {
			.vs_code = Lines_vs,
			.ps_code = Lines_ps,
			.topology = lgx::PrimitiveTopology::LineList,
			.color_formats = { target_format },
			.push_constant_size = sizeof(gpu::LineConstants),
		}, pipeline_creation)
		, is_target_srgb(target_format == lgx::TextureFormat::RGBA8Srgb)
		, view_buffer(ctx, gpu::view_count * sizeof(gpu::View), lgx::BufferType::StorageBuffer)
		, wind_buffer(ctx, gpu::wind_count * sizeof(gpu::Wind), lgx::BufferType::StorageBuffer)
		, lighting_buffer(ctx, sizeof(gpu::LightingParameters), lgx::BufferType::StorageBuffer)
		, shadow_maps(ctx, pipeline_creation)
		, ambient_occlusion(ctx, pipeline_creation)
		, screen_reflections(ctx, light_format, pipeline_creation)
		, water_surface(ctx, light_format, motion_format, pipeline_creation)
		, transparent_pass(ctx, light_format, pipeline_creation)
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
		ambient_occlusion.CreateRenderTargets(ctx, width, height);
		screen_reflections.RemoveTexture();
		water_surface.RemoveRenderTargets();
		transparent_pass.CreateRenderTarget(ctx, width, height);
		bloom.CreateTexture(ctx, width, height);
		CreateHistory(ctx, width, height);
	}

	void Renderer::Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target)
	{
		UploadViews(cmd_buf, scene, camera);
		UploadWind(cmd_buf, scene.wind);
		RenderSunShadows(cmd_buf, scene);
		RenderLocalShadows(cmd_buf, scene, camera);

		RenderGeometry(cmd_buf, scene);
		const u32 occlusion_texture = ambient_occlusion.Render(cmd_buf, GetGeometryTextures(), lighting_buffer.Index(), scene.lighting.sky, temporal_antialiasing.GetJitter());
		RenderSunAndSky(cmd_buf, occlusion_texture);
		RenderLocalLights(cmd_buf, scene);
		RenderReflections(cmd_buf, scene, camera.position, occlusion_texture);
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
				.particle_share_texture = scene.transparent_draws.HasParticles() ? transparent_pass.ParticleShareTexture() : gpu::no_texture,
			};
			light_texture = temporal_antialiasing.Blend(cmd_buf, inputs, camera);
		}
		RenderToTarget(cmd_buf, scene, camera, light_texture, target);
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

	static float get_turns(double time, double seconds_per_turn)
	{
		const double turns = time / seconds_per_turn;
		return static_cast<float>(turns - std::floor(turns));
	}

	static gpu::Wind create_gpu_wind(const Wind& wind)
	{
		constexpr float speed_of_a_breeze = 5.0f;
		constexpr double seconds_per_long_wave = 3.1;
		constexpr double seconds_per_short_wave = 1.3;
		const bool is_still = wind.direction.x() == 0.0f && wind.direction.y() == 0.0f;
		return {
			.direction = is_still ? lma::vec2(0.0f, 0.0f) : wind.direction.GetNormalized(),
			.strength = is_still ? 0.0f : wind.speed / speed_of_a_breeze,
			.long_wave_turns = get_turns(wind.time, seconds_per_long_wave),
			.short_wave_turns = get_turns(wind.time, seconds_per_short_wave),
		};
	}

	void Renderer::UploadWind(lgx::CommandBuffer& cmd_buf, const Wind& wind)
	{
		const gpu::Wind gpu_wind = create_gpu_wind(wind);
		std::array<gpu::Wind, gpu::wind_count> winds{};
		winds[gpu::current_wind] = gpu_wind;
		winds[gpu::previous_wind] = temporal_antialiasing.HasHistory() ? wind_of_last_image : gpu_wind;
		wind_of_last_image = gpu_wind;

		cmd_buf.Barrier(wind_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(winds.data(), sizeof(winds), wind_buffer);
		cmd_buf.Barrier(wind_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::RenderSunShadows(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		const Sun& sun = scene.lighting.sun;
		const bool has_sunlight = sun.illuminance.x() > 0.0f || sun.illuminance.y() > 0.0f || sun.illuminance.z() > 0.0f;
		if (!has_sunlight || sun.shadow_distance <= 0.0f)
		{
			return;
		}

		const lgx::GpuTimer timer(cmd_buf, "Sun shadows");
		for (u32 cascade = 0; cascade < gpu::cascade_count; cascade++)
		{
			const DrawnView view{ .source = DrawnView::Source::Sun, .buffer = view_buffer.Index(), .index = gpu::first_cascade_view + cascade };
			RenderShadowMap(cmd_buf, scene, shadow_maps.GetCascade(cascade), view);
		}
	}

	void Renderer::RenderLocalShadows(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera)
	{
		const std::span<LocalShadows::Light> lights = scene.local_shadows.Lights();
		const bool has_shadows = std::ranges::any_of(lights, [](const LocalShadows::Light& light) { return !light.shadow_maps.empty(); });
		if (!has_shadows)
		{
			return;
		}

		const lgx::GpuTimer timer(cmd_buf, "Shadows of local lights");
		const ViewSides view_sides(CreateStillView(camera));
		for (u32 light_index = 0; light_index < lights.size(); light_index++)
		{
			LocalShadows::Light& light = lights[light_index];
			if (light.shadow_maps.empty() || !view_sides.MayContain(light.position, light.range))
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
		DrawPolygonParticles(cmd_buf, scene, view);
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
			.material_buffer = scene.material_buffer.Current().Index(),
			.wind_buffer = wind_buffer.Index(),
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
			.wind_buffer = wind_buffer.Index(),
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

	lgx::GraphicsPipeline& Renderer::GetPolygonParticlePipeline(DrawnView::Source source)
	{
		switch (source)
		{
		case DrawnView::Source::Sun:
			return shadow_maps.GetSunParticlePipeline();
		case DrawnView::Source::LocalLight:
			return shadow_maps.GetLocalLightParticlePipeline();
		default:
			return polygon_particle_pipeline.Get();
		}
	}

	void Renderer::DrawPolygonParticles(lgx::CommandBuffer& cmd_buf, Scene& scene, const DrawnView& view)
	{
		PolygonParticleDraws& particles = scene.polygon_particle_draws;
		if (particles.Draws().empty())
		{
			return;
		}

		cmd_buf.BindIndexBuffer(scene.mesh_buffers.Indices(), lgx::IndexFormat::U32);
		cmd_buf.BindPipeline(GetPolygonParticlePipeline(view.source));
		for (const PolygonParticleDraws::Draw& draw : particles.Draws())
		{
			const gpu::PolygonParticleConstants constants{
				.view_buffer = view.buffer,
				.view_index = view.index,
				.position_buffer = scene.mesh_buffers.Positions().Index(),
				.particle_buffer = particles.Particles().Index(),
				.first_vertex = draw.first_vertex,
				.first_particle = draw.first_particle,
			};
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.DrawIndexed(draw.index_count, draw.particle_count, draw.first_index);
		}
	}

	void Renderer::RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		const lgx::GpuTimer timer(cmd_buf, "Geometry");
		PickVisibleInstances(cmd_buf, scene, scene.draws.Buffers(), GetCameraView());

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
		DrawPolygonParticles(cmd_buf, scene, GetCameraView());
		cmd_buf.EndRendering();

		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(motion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::DepthRead);
	}

	gpu::GeometryTextures Renderer::GetGeometryTextures() const
	{
		return {
			.base_color_metallic = base_color_metallic.Index(),
			.normal_roughness_occlusion = normal_roughness_occlusion.Index(),
			.depth = depth.Index(),
		};
	}

	void Renderer::RenderSunAndSky(lgx::CommandBuffer& cmd_buf, u32 occlusion_texture)
	{
		const lgx::GpuTimer timer(cmd_buf, "Sun and sky");
		const gpu::LightingConstants constants{
			.textures = GetGeometryTextures(),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.occlusion_texture = occlusion_texture,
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

		const lgx::GpuTimer timer(cmd_buf, "Local lights");
		const gpu::LocalLightConstants constants{
			.textures = GetGeometryTextures(),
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

	void Renderer::RenderReflections(lgx::CommandBuffer& cmd_buf, const Scene& scene, const lma::vec3& camera_position, u32 occlusion_texture)
	{
		const float distance = scene.lighting.reflection_distance;
		if (distance <= 0.0f)
		{
			return;
		}

		const ScreenReflections::Inputs inputs{
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.occlusion_texture = occlusion_texture,
			.distance = distance,
			.lowest_height = scene.water ? scene.water->height - camera_position.y() : std::numeric_limits<float>::lowest(),
			.has_history = temporal_antialiasing.HasHistory(),
			.pattern_shift = temporal_antialiasing.GetJitter(),
		};
		screen_reflections.Render(cmd_buf, light, GetGeometryTextures(), inputs);
	}

	void Renderer::RenderWater(lgx::CommandBuffer& cmd_buf, Scene& scene, const lma::vec3& camera_position)
	{
		if (!scene.water)
		{
			return;
		}

		const lgx::GpuTimer timer(cmd_buf, "Water");
		const WaterSurface::Targets targets{ .light = light, .motion = motion, .depth = depth };
		const float reflection_distance = scene.lighting.reflection_distance;
		const WaterSurface::Inputs inputs{
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
			.light_count = scene.light_count,
			.jitter = temporal_antialiasing.GetJitter(),
			.blurred_light_texture = reflection_distance > 0.0f ? screen_reflections.BlurredLightTexture() : gpu::no_texture,
			.normal_texture = normal_roughness_occlusion.Index(),
			.reflection_distance = reflection_distance,
		};
		water_surface.Render(cmd_buf, *scene.water, camera_position, targets, inputs);
	}

	void Renderer::RenderFog(lgx::CommandBuffer& cmd_buf, const Scene& scene)
	{
		if (!scene.fog)
		{
			return;
		}

		const lgx::GpuTimer timer(cmd_buf, "Fog");
		const gpu::FogConstants constants{
			.textures = GetGeometryTextures(),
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

		const lgx::GpuTimer timer(cmd_buf, "Transparent things and particles");
		DrawBuffers& draws = scene.transparent_draws.Buffers();
		PickVisibleInstances(cmd_buf, scene, draws, GetCameraView());

		const TransparentPass::Targets targets{ .light = light, .depth = depth };
		const TransparentPass::Contents contents{
			.draws = scene.transparent_draws,
			.mesh_indices = scene.mesh_buffers.Indices(),
			.particles = scene.particle_buffers,
		};
		const gpu::GeometryConstants geometry = GetGeometryConstants(scene, draws, GetCameraView());
		const TransparentPass::Inputs inputs{
			.geometry = geometry,
			.lighting_buffer = lighting_buffer.Index(),
			.light_buffer = scene.light_buffer.Current().Index(),
			.light_count = scene.light_count,
			.exposure = camera.exposure,
		};
		transparent_pass.Render(cmd_buf, targets, contents, inputs);
	}

	void Renderer::RenderToTarget(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, u32 light_texture, lgx::TextureView target)
	{
		const u32 bloom_texture = camera.bloom > 0.0f ? bloom.Render(cmd_buf, light_texture, camera.exposure) : gpu::no_texture;

		cmd_buf.BeginRendering({
			.color_targets = { { .view = target } },
			.width = Width(),
			.height = Height(),
		});
		DrawTonemapped(cmd_buf, light_texture, bloom_texture, camera);
		DrawLines(cmd_buf, scene, camera);
		cmd_buf.EndRendering();
	}

	void Renderer::DrawTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, u32 bloom_texture, const Camera& camera)
	{
		const gpu::TonemappingConstants constants{
			.light_texture = light_texture,
			.bloom_texture = bloom_texture,
			.bloom = camera.bloom,
			.exposure = camera.exposure,
			.tint = camera.color_grading.tint,
			.contrast = camera.color_grading.contrast,
			.saturation = camera.color_grading.saturation,
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};

		const lgx::GpuTimer timer(cmd_buf, "Tonemapping");
		DrawFullscreenTriangle(cmd_buf, tonemapping_pipeline.Get(), constants);
	}

	void Renderer::DrawLines(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera)
	{
		if (scene.line_count == 0)
		{
			return;
		}

		const gpu::View view = CreateStillView(camera);
		const gpu::LineConstants constants{
			.clip_from_relative = view.clip_from_relative,
			.camera_position = view.camera_position,
			.line_buffer = scene.line_buffer.Current().Index(),
			.depth_texture = depth.Index(),
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};

		const lgx::GpuTimer timer(cmd_buf, "Lines");
		cmd_buf.BindPipeline(line_pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(gpu::line_vertex_count * scene.line_count, 1);
	}
}

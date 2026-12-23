#include <lutra-3d/Renderer.h>
#include <lutra-math/Matrix.h>
#include <algorithm>
#include <cmath>

#include "shaders/Culling.cs.h"
#include "shaders/Geometry.ps.h"
#include "shaders/Geometry.vs.h"
#include "shaders/GeometryCutout.ps.h"
#include "shaders/Lighting.ps.h"
#include "shaders/Lighting.vs.h"
#include "shaders/LocalLights.ps.h"
#include "shaders/LocalLights.vs.h"
#include "shaders/ShadowMap.ps.h"
#include "shaders/ShadowMap.vs.h"
#include "shaders/ShadowMapCutout.ps.h"
#include "shaders/ShadowMapCutout.vs.h"
#include "shaders/SkyWeights.cs.h"
#include "shaders/TemporalAntialiasing.ps.h"
#include "shaders/TemporalAntialiasing.vs.h"
#include "shaders/Tonemapping.ps.h"
#include "shaders/Tonemapping.vs.h"

namespace l3d
{
	static constexpr lgx::TextureFormat base_color_metallic_format = lgx::TextureFormat::RGBA8Srgb;
	static constexpr lgx::TextureFormat normal_roughness_occlusion_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat motion_format = lgx::TextureFormat::RG16Float;
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;

	/* As in LightingParameters.hlsli */
	static constexpr u32 shadow_map_size = 2048;
	static constexpr u32 shadow_map_border = 8;

	/* As in Scene.hlsli */
	static constexpr u32 camera_view = 0;
	static constexpr u32 first_cascade_view = 1;
	static constexpr u32 previous_camera_view = 5;
	static constexpr u32 view_count = 6;

	/* As in Sky.hlsli */
	static constexpr u32 sky_weights_width = 64;
	static constexpr u32 sky_weights_height = 16;

	/* As laid out in Scene.hlsli */
	struct GpuView
	{
		lma::mat4 clip_from_relative{};
		lma::vec4 camera_position{};
	};
	static_assert(sizeof(GpuView) == 80);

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
		std::array<u32, 4> shadow_maps{};
		std::array<float, 4> shadow_texel_sizes{};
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

	struct GeometryConstants
	{
		u32 view_buffer{};
		u32 view_index{};
		u32 vertex_buffer{};
		u32 material_buffer{};
		u32 instance_buffer{};
		u32 previous_transform_buffer{};
		u32 visible_instance_buffer{};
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

	struct TemporalAntialiasingConstants
	{
		u32 light_texture{};
		u32 motion_texture{};
		u32 depth_texture{};
		u32 history_texture{};
		u32 view_buffer{};
		u32 lighting_buffer{};
		float exposure{};
		u32 has_history{};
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

	/* Both sides of a triangle cast shadows, whatever the material is, so that nothing shines through an open mesh. The
	   depth is clamped to keep what is between the sun and the area that the shadow map covers. */
	static lgx::GraphicsPipeline create_shadow_pipeline(lgx::GraphicsContext& ctx, lgx::ShaderCode vs_code, lgx::ShaderCode ps_code)
	{
		return lgx::GraphicsPipeline(ctx, {
			.vs_code = vs_code,
			.ps_code = ps_code,
			.ds_info = { .depth_enabled = true, .depth_clamp_enabled = true },
			.color_formats = {},
			.push_constant_size = sizeof(GeometryConstants),
		});
	}

	Renderer::Renderer(lgx::GraphicsContext& ctx, u32 width, u32 height, lgx::TextureFormat target_format)
		: culling_pipeline(ctx, {
			.cs_code = Culling_cs,
			.push_constant_size = sizeof(CullingConstants),
		})
		, shadow_pipeline(create_shadow_pipeline(ctx, ShadowMap_vs, ShadowMap_ps))
		, cutout_shadow_pipeline(create_shadow_pipeline(ctx, ShadowMapCutout_vs, ShadowMapCutout_ps))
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
		, temporal_antialiasing_pipeline(ctx, {
			.vs_code = TemporalAntialiasing_vs,
			.ps_code = TemporalAntialiasing_ps,
			.color_formats = { light_format },
			.push_constant_size = sizeof(TemporalAntialiasingConstants),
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
	{
		for (const bool is_cutout : { false, true })
		{
			for (const bool is_double_sided : { false, true })
			{
				const Scene::SurfaceType type{ .is_cutout = is_cutout, .is_double_sided = is_double_sided };
				geometry_pipelines[type.Index()] = create_geometry_pipeline(ctx, is_cutout, is_double_sided);
			}
		}

		for (lgx::DepthStencilBuffer& shadow_map : shadow_maps)
		{
			shadow_map = lgx::DepthStencilBuffer(ctx, shadow_map_size, shadow_map_size, lgx::DepthStencilFormat::D32);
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
		history_length = 0;
		history = {};
		older_history = {};
		if (antialiasing == Antialiasing::Temporal)
		{
			history = lgx::RenderTarget(ctx, width, height, light_format);
			older_history = lgx::RenderTarget(ctx, width, height, light_format);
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
			for (u32 cascade = 0; cascade < cascade_count; cascade++)
			{
				PickVisibleInstances(cmd_buf, scene, first_cascade_view + cascade);
				RenderShadowMap(cmd_buf, scene, cascade);
			}
		}

		PickVisibleInstances(cmd_buf, scene, camera_view);
		RenderGeometry(cmd_buf, scene);
		RenderSunAndSky(cmd_buf);
		RenderLocalLights(cmd_buf, scene);
		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);

		if (antialiasing == Antialiasing::Temporal)
		{
			BlendWithHistory(cmd_buf, camera);
		}
		RenderTonemapped(cmd_buf, antialiasing == Antialiasing::Temporal ? history.Index() : light.Index(), camera.exposure, target);
	}

	static lma::vec3 column(const lma::mat4& matrix, int index)
	{
		return { matrix[index], matrix[4 + index], matrix[8 + index] };
	}

	/* The rays go to one unit in front of the camera: to the middle of the image, and from there to its edges */
	struct CameraRays
	{
		lma::vec3 forward{};
		lma::vec3 right{};
		lma::vec3 down{};
	};

	static CameraRays get_rays(const Camera& camera, float aspect_ratio)
	{
		const lma::mat4 rotation = camera.rotation.ToMat4();
		const float half_height = std::tan(0.5f * camera.vertical_field_of_view.ToRadians());
		return {
			.forward = -column(rotation, 2),
			.right = column(rotation, 0) * (half_height * aspect_ratio),
			.down = -column(rotation, 1) * half_height,
		};
	}

	static float get_halton(u32 index, u32 base)
	{
		float result = 0.0f;
		float digit_value = 1.0f;
		for (; index > 0; index /= base)
		{
			digit_value /= static_cast<float>(base);
			result += digit_value * static_cast<float>(index % base);
		}
		return result;
	}

	/* How far an image is moved, from -0.5 to 0.5 pixels. A few of them after each other are spread evenly over a pixel. The
	   first is not moved, so that a single image is the same as without antialiasing. */
	static lma::vec2 get_jitter(u32 history_length)
	{
		if (history_length == 0)
		{
			return { 0.0f, 0.0f };
		}
		constexpr u32 jitter_count = 16;
		const u32 index = 1 + history_length % jitter_count;
		return { get_halton(index, 2) - 0.5f, get_halton(index, 3) - 0.5f };
	}

	/* The depth is the near plane divided by the distance, which goes from 1 to 0 at an infinite distance. That spreads
	   the precision of floats evenly over the distances. The offset moves the image, where one is half of its size. */
	static GpuView create_camera_view(const Camera& camera, const CameraRays& rays, const lma::vec2& offset)
	{
		const lma::vec3 clip_x = rays.right / lma::vec3::Dot(rays.right, rays.right) + rays.forward * offset.x();
		const lma::vec3 clip_y = rays.down / lma::vec3::Dot(rays.down, rays.down) + rays.forward * offset.y();
		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), 0.0f,
				clip_y.x(), clip_y.y(), clip_y.z(), 0.0f,
				0.0f, 0.0f, 0.0f, camera.near_plane,
				rays.forward.x(), rays.forward.y(), rays.forward.z(), 0.0f,
			},
			.camera_position = { camera.position, 0.0f },
		};
	}

	/* What a shadow map covers, relative to the camera */
	struct ShadowArea
	{
		lma::vec3 center{};
		float texel_size{};
	};

	/* Around everything that the camera sees up to a distance. The size does not change when the camera turns, which would
	   make the edges of the shadows flicker. */
	static ShadowArea get_shadow_area(const CameraRays& rays, float distance)
	{
		/* The smallest sphere around a pyramid touches its top and the corners of its base, or only the corners if the
		   pyramid is wide */
		const float corner_distance_squared = lma::vec3::Dot(rays.right, rays.right) + lma::vec3::Dot(rays.down, rays.down);
		const float center_distance = std::min(0.5f * (1.0f + corner_distance_squared), 1.0f);
		const float radius = std::max(center_distance, std::sqrt(corner_distance_squared));
		return {
			.center = rays.forward * (center_distance * distance),
			.texel_size = 2.0f * radius * distance / static_cast<float>(shadow_map_size - 2 * shadow_map_border),
		};
	}

	/* The closest offset to a wanted one from the camera, where the texels are at the same places in the scene as they were
	   for the last position of the camera. Doubles keep it exact far away from the origin. */
	static float snap_to_texels(const lma::vec3& axis, const lma::vec3& camera_position, float wanted_offset, float texel_size)
	{
		double camera_offset = 0.0;
		for (int i = 0; i < 3; i++)
		{
			camera_offset += static_cast<double>(axis[i]) * camera_position[i];
		}
		const double snapped_offset = std::round((camera_offset + wanted_offset) / texel_size) * texel_size;
		return static_cast<float>(snapped_offset - camera_offset);
	}

	/* Looks along the sunlight. The depth goes from 1 on the side of the sun to 0 on the other. */
	static GpuView create_shadow_view(const Camera& camera, const ShadowArea& area, const lma::vec3& direction_to_sun)
	{
		const bool is_sun_near_zenith = std::abs(direction_to_sun.y()) > 0.9f;
		const lma::vec3 other_direction = is_sun_near_zenith ? lma::vec3(1.0f, 0.0f, 0.0f) : lma::vec3(0.0f, 1.0f, 0.0f);
		const lma::vec3 right = lma::vec3::Cross(other_direction, direction_to_sun).GetNormalized();
		const lma::vec3 up = lma::vec3::Cross(direction_to_sun, right);

		const float half_size = 0.5f * static_cast<float>(shadow_map_size) * area.texel_size;
		const float center_x = snap_to_texels(right, camera.position, lma::vec3::Dot(right, area.center), area.texel_size);
		const float center_y = snap_to_texels(up, camera.position, lma::vec3::Dot(up, area.center), area.texel_size);
		const float center_z = lma::vec3::Dot(direction_to_sun, area.center);

		const lma::vec3 clip_x = right / half_size;
		const lma::vec3 clip_y = up / half_size;
		const lma::vec3 clip_z = direction_to_sun / (2.0f * half_size);
		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), -center_x / half_size,
				clip_y.x(), clip_y.y(), clip_y.z(), -center_y / half_size,
				clip_z.x(), clip_z.y(), clip_z.z(), 0.5f - center_z / (2.0f * half_size),
				0.0f, 0.0f, 0.0f, 1.0f,
			},
			.camera_position = { camera.position, 0.0f },
		};
	}

	void Renderer::UploadViews(lgx::CommandBuffer& cmd_buf, const Camera& camera, const Sun& sun, const Sky& sky)
	{
		const float aspect_ratio = static_cast<float>(Width()) / static_cast<float>(Height());
		const CameraRays rays = get_rays(camera, aspect_ratio);
		const lma::vec3 direction_to_sun = -sun.direction.GetNormalized();

		const lma::vec2 jitter = get_jitter(history_length);
		const lma::vec2 offset{ 2.0f * jitter.x() / static_cast<float>(Width()), 2.0f * jitter.y() / static_cast<float>(Height()) };
		GpuLighting lighting{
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
		};

		static_assert(view_count == previous_camera_view + 1 && previous_camera_view == first_cascade_view + cascade_count);
		std::array<GpuView, view_count> views{};
		views[camera_view] = create_camera_view(camera, rays, offset);
		const Camera& last_camera = history_length > 0 ? previous_camera : camera;
		views[previous_camera_view] = create_camera_view(last_camera, get_rays(last_camera, aspect_ratio), offset);
		constexpr float distance_ratio = 3.0f;
		float distance = sun.shadow_distance;
		for (u32 i = 0; i < cascade_count; i++)
		{
			const u32 cascade = cascade_count - 1 - i;
			const ShadowArea area = get_shadow_area(rays, distance);
			views[first_cascade_view + cascade] = create_shadow_view(camera, area, direction_to_sun);
			lighting.shadow_maps[cascade] = shadow_maps[cascade].Index();
			lighting.shadow_texel_sizes[cascade] = area.texel_size;
			distance /= distance_ratio;
		}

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
			lgx::GraphicsPipeline& pipeline_for_shadows = range.surface_type.is_cutout ? cutout_shadow_pipeline : shadow_pipeline;
			cmd_buf.BindPipeline(view_index == camera_view ? geometry_pipelines[range.surface_type.Index()] : pipeline_for_shadows);
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.DrawIndexedIndirect(scene.draw_arguments_buffer.Current(), range.draw_count, range.first_draw * sizeof(lgx::DrawIndexedArguments));
		}
	}

	void Renderer::RenderShadowMap(lgx::CommandBuffer& cmd_buf, Scene& scene, u32 cascade)
	{
		lgx::DepthStencilBuffer& shadow_map = shadow_maps[cascade];
		cmd_buf.Barrier(shadow_map, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::DepthAttachment);
		cmd_buf.BeginRendering({
			.depth_target = { .view = shadow_map.DefaultView(), .clear_depth = 0.0f },
			.width = shadow_map_size,
			.height = shadow_map_size,
		});
		DrawVisibleInstances(cmd_buf, scene, first_cascade_view + cascade);
		cmd_buf.EndRendering();
		cmd_buf.Barrier(shadow_map, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::ShaderRead);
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

	/* One triangle that covers the whole target */
	static void draw_fullscreen(lgx::CommandBuffer& cmd_buf, lgx::GraphicsPipeline& pipeline, const auto& constants, lgx::TextureView target, u32 width, u32 height)
	{
		cmd_buf.BeginRendering({
			.color_targets = { { .view = target } },
			.width = width,
			.height = height,
		});
		cmd_buf.BindPipeline(pipeline);
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Draw(3, 1);
		cmd_buf.EndRendering();
	}

	void Renderer::RenderSunAndSky(lgx::CommandBuffer& cmd_buf)
	{
		const LightingConstants constants{
			.textures = get_indices(base_color_metallic, normal_roughness_occlusion, depth),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		draw_fullscreen(cmd_buf, lighting_pipeline, constants, light.DefaultView(), Width(), Height());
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

	void Renderer::BlendWithHistory(lgx::CommandBuffer& cmd_buf, const Camera& camera)
	{
		std::swap(history, older_history);
		constexpr float smallest_exposure = 1e-6f;
		const TemporalAntialiasingConstants constants{
			.light_texture = light.Index(),
			.motion_texture = motion.Index(),
			.depth_texture = depth.Index(),
			.history_texture = older_history.Index(),
			.view_buffer = view_buffer.Index(),
			.lighting_buffer = lighting_buffer.Index(),
			.exposure = std::max(camera.exposure, smallest_exposure),
			.has_history = history_length > 0 ? 1u : 0u,
		};

		cmd_buf.Barrier(history, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		draw_fullscreen(cmd_buf, temporal_antialiasing_pipeline, constants, history.DefaultView(), Width(), Height());
		cmd_buf.Barrier(history, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);

		history_length++;
		previous_camera = camera;
	}

	void Renderer::RenderTonemapped(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure, lgx::TextureView target)
	{
		const TonemappingConstants constants{
			.light_texture = light_texture,
			.exposure = exposure,
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};
		draw_fullscreen(cmd_buf, tonemapping_pipeline, constants, target, Width(), Height());
	}
}

#include <lutra-3d/Renderer.h>
#include <lutra-math/Matrix.h>
#include <cmath>

#include "shaders/Culling.cs.h"
#include "shaders/Geometry.ps.h"
#include "shaders/Geometry.vs.h"
#include "shaders/GeometryCutout.ps.h"
#include "shaders/Lighting.ps.h"
#include "shaders/Lighting.vs.h"
#include "shaders/Tonemapping.ps.h"
#include "shaders/Tonemapping.vs.h"

namespace l3d
{
	static constexpr lgx::TextureFormat base_color_metallic_format = lgx::TextureFormat::RGBA8Srgb;
	static constexpr lgx::TextureFormat normal_roughness_occlusion_format = lgx::TextureFormat::RGBA16Float;
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;

	/* As laid out in Scene.hlsli */
	struct GpuView
	{
		lma::mat4 clip_from_relative{};
		lma::vec4 camera_position{};
		lma::vec4 ray_forward{};
		lma::vec4 ray_right{};
		lma::vec4 ray_down{};
		lma::vec4 direction_to_sun{};
		lma::vec4 sun_illuminance{};
		lma::vec4 sky_color{};
	};
	static_assert(sizeof(GpuView) == 176);

	struct CullingConstants
	{
		u32 view_buffer{};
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
		u32 vertex_buffer{};
		u32 material_buffer{};
		u32 instance_buffer{};
		u32 visible_instance_buffer{};
	};

	struct LightingConstants
	{
		u32 view_buffer{};
		u32 base_color_metallic_texture{};
		u32 normal_roughness_occlusion_texture{};
		u32 depth_texture{};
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
			.color_formats = { base_color_metallic_format, normal_roughness_occlusion_format, light_format },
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
		, tonemapping_pipeline(ctx, {
			.vs_code = Tonemapping_vs,
			.ps_code = Tonemapping_ps,
			.color_formats = { target_format },
			.push_constant_size = sizeof(TonemappingConstants),
		})
		, is_target_srgb(target_format == lgx::TextureFormat::RGBA8Srgb)
		, view_buffer(ctx, sizeof(GpuView), lgx::BufferType::StorageBuffer)
	{
		for (const bool is_cutout : { false, true })
		{
			for (const bool is_double_sided : { false, true })
			{
				const Scene::SurfaceType type{ .is_cutout = is_cutout, .is_double_sided = is_double_sided };
				geometry_pipelines[type.Index()] = create_geometry_pipeline(ctx, is_cutout, is_double_sided);
			}
		}

		CreateRenderTargets(ctx, width, height);
	}

	void Renderer::Resize(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		ctx.WaitIdle();
		CreateRenderTargets(ctx, width, height);
	}

	void Renderer::CreateRenderTargets(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		base_color_metallic = lgx::RenderTarget(ctx, width, height, base_color_metallic_format);
		normal_roughness_occlusion = lgx::RenderTarget(ctx, width, height, normal_roughness_occlusion_format);
		depth = lgx::DepthStencilBuffer(ctx, width, height, lgx::DepthStencilFormat::D32);
		light = lgx::RenderTarget(ctx, width, height, light_format);
	}

	void Renderer::Render(lgx::CommandBuffer& cmd_buf, Scene& scene, const Camera& camera, lgx::TextureView target)
	{
		UploadView(cmd_buf, camera, scene.lighting);
		PickVisibleInstances(cmd_buf, scene);
		RenderGeometry(cmd_buf, scene);
		RenderLight(cmd_buf);
		RenderTonemapped(cmd_buf, camera.exposure, target);
	}

	static lma::vec3 column(const lma::mat4& matrix, int index)
	{
		return { matrix[index], matrix[4 + index], matrix[8 + index] };
	}

	/* The depth is the near plane divided by the distance, which goes from 1 to 0 at an infinite distance. That spreads
	   the precision of floats evenly over the distances. */
	static GpuView create_view(const Camera& camera, float aspect_ratio, const Lighting& lighting)
	{
		const lma::mat4 rotation = camera.rotation.ToMat4();
		const lma::vec3 right = column(rotation, 0);
		const lma::vec3 up = column(rotation, 1);
		const lma::vec3 forward = -column(rotation, 2);

		const float half_height = std::tan(0.5f * camera.vertical_field_of_view.ToRadians());
		const float half_width = half_height * aspect_ratio;
		const lma::vec3 clip_x = right / half_width;
		const lma::vec3 clip_y = -up / half_height;

		return {
			.clip_from_relative = {
				clip_x.x(), clip_x.y(), clip_x.z(), 0.0f,
				clip_y.x(), clip_y.y(), clip_y.z(), 0.0f,
				0.0f, 0.0f, 0.0f, camera.near_plane,
				forward.x(), forward.y(), forward.z(), 0.0f,
			},
			.camera_position = { camera.position, 0.0f },
			.ray_forward = { forward, 0.0f },
			.ray_right = { right * half_width, 0.0f },
			.ray_down = { -up * half_height, 0.0f },
			.direction_to_sun = { -lighting.sun.direction.GetNormalized(), 0.0f },
			.sun_illuminance = { lighting.sun.illuminance, 0.0f },
			.sky_color = { lighting.sky_color, 0.0f },
		};
	}

	void Renderer::UploadView(lgx::CommandBuffer& cmd_buf, const Camera& camera, const Lighting& lighting)
	{
		const float aspect_ratio = static_cast<float>(Width()) / static_cast<float>(Height());
		const GpuView view = create_view(camera, aspect_ratio, lighting);

		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::TransferDst);
		cmd_buf.ScheduleUpload(&view, sizeof(view), view_buffer);
		cmd_buf.Barrier(view_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::PickVisibleInstances(lgx::CommandBuffer& cmd_buf, Scene& scene)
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

		const CullingConstants constants{
			.view_buffer = view_buffer.Index(),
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

	void Renderer::RenderGeometry(lgx::CommandBuffer& cmd_buf, Scene& scene)
	{
		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::DepthAttachment);

		cmd_buf.BeginRendering({
			.color_targets = {
				{ .view = base_color_metallic.DefaultView(), .clear_color = lgx::Color{} },
				{ .view = normal_roughness_occlusion.DefaultView(), .clear_color = lgx::Color{} },
				{ .view = light.DefaultView(), .clear_color = lgx::Color{} },
			},
			.depth_target = { .view = depth.DefaultView(), .clear_depth = 0.0f },
			.width = Width(),
			.height = Height(),
		});
		cmd_buf.BindIndexBuffer(scene.index_buffer.Current(), lgx::IndexFormat::U32);

		const GeometryConstants constants{
			.view_buffer = view_buffer.Index(),
			.vertex_buffer = scene.vertex_buffer.Current().Index(),
			.material_buffer = scene.material_buffer.Current().Index(),
			.instance_buffer = scene.instance_buffer.Current().Index(),
			.visible_instance_buffer = scene.visible_instance_buffer.Current().Index(),
		};
		for (const Scene::DrawRange& range : scene.draw_ranges)
		{
			cmd_buf.BindPipeline(geometry_pipelines[range.surface_type_index]);
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.DrawIndexedIndirect(scene.draw_arguments_buffer.Current(), range.draw_count, range.first_draw * sizeof(lgx::DrawIndexedArguments));
		}
		cmd_buf.EndRendering();

		cmd_buf.Barrier(base_color_metallic, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(normal_roughness_occlusion, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(depth, lgx::ResourceUsage::DepthAttachment, lgx::ResourceUsage::ShaderRead);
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

	void Renderer::RenderLight(lgx::CommandBuffer& cmd_buf)
	{
		const LightingConstants constants{
			.view_buffer = view_buffer.Index(),
			.base_color_metallic_texture = base_color_metallic.Index(),
			.normal_roughness_occlusion_texture = normal_roughness_occlusion.Index(),
			.depth_texture = depth.Index(),
		};

		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ColorAttachment);
		draw_fullscreen(cmd_buf, lighting_pipeline, constants, light.DefaultView(), Width(), Height());
		cmd_buf.Barrier(light, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
	}

	void Renderer::RenderTonemapped(lgx::CommandBuffer& cmd_buf, float exposure, lgx::TextureView target)
	{
		const TonemappingConstants constants{
			.light_texture = light.Index(),
			.exposure = exposure,
			.is_target_srgb = is_target_srgb ? 1u : 0u,
		};
		draw_fullscreen(cmd_buf, tonemapping_pipeline, constants, target, Width(), Height());
	}
}

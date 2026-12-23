#include <lutra-3d/internal/TemporalAntialiasing.h>
#include <algorithm>
#include <utility>

#include "FullscreenTriangle.h"
#include "shaders/TemporalAntialiasing.ps.h"
#include "shaders/TemporalAntialiasing.vs.h"

namespace l3d
{
	/* As laid out in TemporalAntialiasing.hlsl */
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

	TemporalAntialiasing::TemporalAntialiasing(lgx::GraphicsContext& ctx, lgx::TextureFormat light_format)
		: pipeline(ctx, {
			.vs_code = TemporalAntialiasing_vs,
			.ps_code = TemporalAntialiasing_ps,
			.color_formats = { light_format },
			.push_constant_size = sizeof(TemporalAntialiasingConstants),
		})
		, light_format(light_format)
	{
	}

	void TemporalAntialiasing::StartHistory(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		RemoveHistory();
		history = lgx::RenderTarget(ctx, width, height, light_format);
		older_history = lgx::RenderTarget(ctx, width, height, light_format);
	}

	void TemporalAntialiasing::RemoveHistory()
	{
		history_length = 0;
		history = {};
		older_history = {};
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

	lma::vec2 TemporalAntialiasing::GetJitter() const
	{
		if (history_length == 0)
		{
			return { 0.0f, 0.0f };
		}
		constexpr u32 jitter_count = 16;
		const u32 index = 1 + history_length % jitter_count;
		return { get_halton(index, 2) - 0.5f, get_halton(index, 3) - 0.5f };
	}

	u32 TemporalAntialiasing::Blend(lgx::CommandBuffer& cmd_buf, const Inputs& inputs, const Camera& camera)
	{
		std::swap(history, older_history);
		constexpr float smallest_exposure = 1e-6f;
		const TemporalAntialiasingConstants constants{
			.light_texture = inputs.light_texture,
			.motion_texture = inputs.motion_texture,
			.depth_texture = inputs.depth_texture,
			.history_texture = older_history.Index(),
			.view_buffer = inputs.view_buffer,
			.lighting_buffer = inputs.lighting_buffer,
			.exposure = std::max(camera.exposure, smallest_exposure),
			.has_history = history_length > 0 ? 1u : 0u,
		};

		cmd_buf.Barrier(history, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		DrawFullscreen(cmd_buf, pipeline, constants, history.DefaultView(), history.Width(), history.Height());
		cmd_buf.Barrier(history, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);

		history_length++;
		previous_camera = camera;
		return history.Index();
	}
}

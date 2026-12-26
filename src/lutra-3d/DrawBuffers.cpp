#include <lutra-3d/internal/DrawBuffers.h>
#include <cassert>

namespace l3d
{
	static constexpr u64 initial_candidate_count = 1 << 10;
	static constexpr u64 initial_draw_count = 1 << 8;

	DrawBuffers::DrawBuffers(lgx::GraphicsContext& ctx)
		: candidate_buffer(ctx, initial_candidate_count * sizeof(gpu::Candidate), lgx::ResourceUsage::ShaderRead)
		, box_buffer(ctx, initial_draw_count * sizeof(gpu::Box), lgx::ResourceUsage::ShaderRead)
		, empty_argument_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::TransferSrc)
		, argument_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::IndirectRead)
		, visible_instance_buffer(ctx, initial_candidate_count * sizeof(u32), lgx::ResourceUsage::ShaderRead)
	{
	}

	void DrawBuffers::Reserve(lgx::GraphicsContext& ctx, u64 candidate_count, u64 draw_count)
	{
		candidate_buffer.Reserve(ctx, candidate_count * sizeof(gpu::Candidate));
		box_buffer.Reserve(ctx, draw_count * sizeof(gpu::Box));
		empty_argument_buffer.Reserve(ctx, draw_count * sizeof(lgx::DrawIndexedArguments));
		argument_buffer.Reserve(ctx, draw_count * sizeof(lgx::DrawIndexedArguments));
		visible_instance_buffer.Reserve(ctx, candidate_count * sizeof(u32));
	}

	void DrawBuffers::Upload(lgx::CommandBuffer& cmd_buf, std::span<const gpu::Candidate> candidates, std::span<const lgx::DrawIndexedArguments> arguments, std::span<const gpu::Box> boxes)
	{
		candidate_count = static_cast<u32>(candidates.size());
		draw_count = static_cast<u32>(arguments.size());
		candidate_buffer.Replace(cmd_buf, candidates.data(), candidates.size_bytes());
		empty_argument_buffer.Replace(cmd_buf, arguments.data(), arguments.size_bytes());
		UploadBoxes(cmd_buf, boxes);
	}

	void DrawBuffers::UploadBoxes(lgx::CommandBuffer& cmd_buf, std::span<const gpu::Box> boxes)
	{
		assert(boxes.size() == draw_count);
		box_buffer.Replace(cmd_buf, boxes.data(), boxes.size_bytes());
	}

	bool DrawBuffers::HasOutgrownBuffer() const
	{
		return candidate_buffer.HasOutgrownBuffer()
			|| box_buffer.HasOutgrownBuffer()
			|| empty_argument_buffer.HasOutgrownBuffer()
			|| argument_buffer.HasOutgrownBuffer()
			|| visible_instance_buffer.HasOutgrownBuffer();
	}

	void DrawBuffers::DestroyOutgrownBuffers()
	{
		candidate_buffer.DestroyOutgrownBuffer();
		box_buffer.DestroyOutgrownBuffer();
		empty_argument_buffer.DestroyOutgrownBuffer();
		argument_buffer.DestroyOutgrownBuffer();
		visible_instance_buffer.DestroyOutgrownBuffer();
	}
}

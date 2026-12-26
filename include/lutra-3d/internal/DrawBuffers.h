#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>

namespace l3d
{
	/* What the renderer picks the visible instances from, and what it then draws. See Culling.hlsl. */
	class DrawBuffers
	{
	public:
		explicit DrawBuffers(lgx::GraphicsContext& ctx);

		/* Makes room for at least this many, without keeping the content if that needs other buffers */
		void Reserve(lgx::GraphicsContext& ctx, u64 candidate_count, u64 draw_count);

		/* Replaces all the draws, which there has to be room for. The arguments have no instances yet, and the first instance of
		   a draw is where its visible instances go. */
		void Upload(lgx::CommandBuffer& cmd_buf, std::span<const gpu::Candidate> candidates, std::span<const lgx::DrawIndexedArguments> arguments, std::span<const gpu::Box> boxes);

		/* One for each draw */
		void UploadBoxes(lgx::CommandBuffer& cmd_buf, std::span<const gpu::Box> boxes);

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const;
		void DestroyOutgrownBuffers();

		u32 CandidateCount() const { return candidate_count; }
		u32 DrawCount() const { return draw_count; }

		lgx::Buffer& Candidates() { return candidate_buffer.Current(); }
		lgx::Buffer& Boxes() { return box_buffer.Current(); }
		lgx::Buffer& EmptyArguments() { return empty_argument_buffer.Current(); }

		/* Written by the renderer. The indices of the visible instances of a draw start at its first instance. */
		lgx::Buffer& Arguments() { return argument_buffer.Current(); }
		lgx::Buffer& VisibleInstances() { return visible_instance_buffer.Current(); }

	private:
		u32 candidate_count{};
		u32 draw_count{};
		GrowingBuffer candidate_buffer;
		GrowingBuffer box_buffer;
		GrowingBuffer empty_argument_buffer;
		GrowingBuffer argument_buffer;
		GrowingBuffer visible_instance_buffer;
	};
}

#pragma once
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>

namespace l3d
{
	/* A storage buffer that keeps its content when it gets larger, and with it another index.

	   Writes have to be between BeginWrites and EndWrites, and can not overlap. The GPU does them in the order of the
	   command buffers, so they do not affect the frames that it is still working on. These can also use the buffer from
	   before it grew, which goes to the retired resources. */
	class GrowingBuffer
	{
	public:
		/* What the buffer is used for between the writes, such as ShaderRead or IndexRead */
		GrowingBuffer(lgx::GraphicsContext& ctx, u64 initial_size, lgx::ResourceUsage read_usage);

		/* Makes room for at least size bytes */
		void BeginWrites(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, u64 size);
		void Write(lgx::CommandBuffer& cmd_buf, const void* data, u64 size, u64 offset);
		void EndWrites(lgx::CommandBuffer& cmd_buf);

		/* Writes from the start of the buffer, which there has to be room for, and outside of other writes */
		void Replace(lgx::CommandBuffer& cmd_buf, const void* data, u64 size);

		/* Makes room for at least size bytes without writing to it, and outside of other writes */
		void Grow(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, u64 size);

		/* Makes room for at least size bytes, without keeping the content if that needs another buffer */
		void Reserve(lgx::GraphicsContext& ctx, RetiredResources& retired, u64 size);

		lgx::Buffer& Current() { return buffer; }

	private:
		/* Returns the buffer from before */
		[[nodiscard]] lgx::Buffer ReplaceBuffer(lgx::GraphicsContext& ctx, u64 size);

		lgx::Buffer buffer{};
		lgx::ResourceUsage read_usage{};
	};
}

#include <lutra-3d/Renderer.h>
#include <lutra-gfx/FrameManager.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Window.h>

int main()
{
	constexpr u32 window_width = 800;
	constexpr u32 window_height = 600;
	lgx::Window window(window_width, window_height, "Lutra3D");
	lgx::GraphicsContext graphics_context("Lutra3D", window);
	lgx::FrameManager frame_manager(graphics_context, window_width, window_height);

	const l3d::Renderer renderer({ 0.4f, 0.6f, 0.9f, 1.0f });

	while (window.IsOpen())
	{
		window.RetrieveEvents();
		if (!frame_manager.StartFrame(graphics_context))
		{
			continue;
		}

		renderer.Render(frame_manager.GetCurrentCommandBuffer(), frame_manager.GetCurrentTetureView(), frame_manager.FrameWidth(), frame_manager.FrameHeight());

		frame_manager.EndFrame(graphics_context);
	}

	graphics_context.WaitIdle();

	return 0;
}

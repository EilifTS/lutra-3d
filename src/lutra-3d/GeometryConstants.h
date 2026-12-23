#pragma once
#include <lutra-math/Types.h>

namespace l3d
{
	/* The push constants of the pipelines that draw instances. As laid out in Scene.hlsli. */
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
}

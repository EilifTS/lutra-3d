#pragma once
#include <lutra-math/Types.h>

namespace l3d
{
	/* Identifies something that was added to a scene. It never becomes the handle of something else, so using it after
	   the thing was removed is always noticed. The default handle belongs to nothing. */
	template <typename Tag>
	struct Handle
	{
		u32 index{ UINT32_MAX };
		u32 generation{};

		bool operator==(const Handle&) const = default;
	};

	using TextureHandle = Handle<struct TextureTag>;
	using MeshHandle = Handle<struct MeshTag>;
	using MaterialHandle = Handle<struct MaterialTag>;
	using InstanceHandle = Handle<struct InstanceTag>;
	using LightHandle = Handle<struct LightTag>;
	using EnvironmentHandle = Handle<struct EnvironmentTag>;
	using ParticleLookHandle = Handle<struct ParticleLookTag>;
}

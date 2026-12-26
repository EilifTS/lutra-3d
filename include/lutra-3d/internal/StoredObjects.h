#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/Texture.h>
#include <lutra-3d/internal/MeshBuffers.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Types.h>

namespace l3d
{
	/* What a scene has for each handle. The counts are of the things that use it, which keep it from being removed. */

	struct StoredTexture
	{
		lgx::Texture texture{};
		TextureWrap wrap{};
		u32 material_count{};
		u32 particle_look_count{};
	};

	struct StoredMesh
	{
		MeshBuffers::Mesh geometry{};
		bool is_skinned{};
		u32 instance_count{};
	};

	struct StoredMaterial
	{
		Material material{};
		u32 instance_count{};
	};

	struct StoredInstance
	{
		MeshHandle mesh{};
		MaterialHandle material{};
	};
}

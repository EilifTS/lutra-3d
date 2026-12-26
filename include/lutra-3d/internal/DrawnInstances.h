#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/internal/InstanceDraws.h>
#include <lutra-3d/internal/Skinning.h>
#include <lutra-3d/internal/SlotMap.h>
#include <lutra-3d/internal/StoredObjects.h>
#include <lutra-3d/internal/SurfaceType.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	SurfaceType GetSurfaceType(const Material& material);

	/* The instances of a scene as the draws need them, with those that are transparent on their own. The meshes and materials
	   are looked up for every instance, which is much faster when only what is needed of them follows each other. */
	class DrawnInstances
	{
	public:
		/* Replaces everything */
		void Collect(const SlotMap<MeshTag, StoredMesh>& stored_meshes, const SlotMap<MaterialTag, StoredMaterial>& materials, const SlotMap<InstanceTag, StoredInstance>& instances, const Skinning& skinning);

		/* Only takes the boxes of the skinned instances, which have to be the same as in the last Collect */
		void UpdateBoxes(const Skinning& skinning);

		/* The skinned instances come first, in the order of the skinning, and then the meshes by their index */
		std::span<const InstanceDraws::Mesh> Meshes() const { return meshes; }

		std::span<const InstanceDraws::Instance> Opaque() const { return opaque_instances; }
		std::span<const InstanceDraws::Instance> Transparent() const { return transparent_instances; }

	private:
		std::vector<InstanceDraws::Mesh> meshes{};
		std::vector<InstanceDraws::Instance> opaque_instances{};
		std::vector<InstanceDraws::Instance> transparent_instances{};

		/* Only used by Collect, and kept to not allocate memory each time */
		std::vector<u8> is_skinned_by_mesh{};
		std::vector<SurfaceType> surface_type_by_material{};
	};
}

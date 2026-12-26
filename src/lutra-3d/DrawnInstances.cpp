#include <lutra-3d/internal/DrawnInstances.h>

namespace l3d
{
	SurfaceType GetSurfaceType(const Material& material)
	{
		return {
			.is_cutout = material.alpha_cutoff > 0.0f,
			.is_double_sided = material.double_sided,
			.is_transparent = material.transparency != Transparency::None,
		};
	}

	void DrawnInstances::Collect(const SlotMap<MeshTag, StoredMesh>& stored_meshes, const SlotMap<MaterialTag, StoredMaterial>& materials, const SlotMap<InstanceTag, StoredInstance>& instances, const Skinning& skinning)
	{
		meshes.clear();
		opaque_instances.clear();
		transparent_instances.clear();

		surface_type_by_material.assign(materials.SlotCount(), {});
		for (u32 material_index = 0; material_index < materials.SlotCount(); material_index++)
		{
			const StoredMaterial* const material = materials.Find(material_index);
			if (material != nullptr)
			{
				surface_type_by_material[material_index] = GetSurfaceType(material->material);
			}
		}

		/* A skinned instance has vertices of its own, so it is drawn like a mesh that nothing else uses */
		for (const Skinning::Instance& skinned_instance : skinning.Instances())
		{
			const StoredInstance& instance = *instances.Find(skinned_instance.instance_index);
			const StoredMesh& mesh = *stored_meshes.Find(instance.mesh.index);
			const SurfaceType surface_type = surface_type_by_material[instance.material.index];
			(surface_type.is_transparent ? transparent_instances : opaque_instances).push_back({
				.instance_index = skinned_instance.instance_index,
				.mesh_index = static_cast<u32>(meshes.size()),
				.surface_type = surface_type,
			});
			meshes.push_back({
				.first_vertex = skinned_instance.first_vertex,
				.first_index = static_cast<u32>(mesh.geometry.first_index),
				.index_count = mesh.geometry.index_count,
				.box = skinned_instance.box,
			});
		}

		const u32 skinned_instance_count = static_cast<u32>(meshes.size());
		meshes.resize(size_t(skinned_instance_count) + stored_meshes.SlotCount());
		is_skinned_by_mesh.assign(stored_meshes.SlotCount(), false);
		for (u32 mesh_index = 0; mesh_index < stored_meshes.SlotCount(); mesh_index++)
		{
			const StoredMesh* const mesh = stored_meshes.Find(mesh_index);
			if (mesh != nullptr)
			{
				meshes[skinned_instance_count + mesh_index] = {
					.first_vertex = static_cast<u32>(mesh->geometry.first_vertex),
					.first_index = static_cast<u32>(mesh->geometry.first_index),
					.index_count = mesh->geometry.index_count,
					.box = mesh->geometry.box,
				};
				is_skinned_by_mesh[mesh_index] = mesh->is_skinned;
			}
		}

		for (u32 instance_index = 0; instance_index < instances.SlotCount(); instance_index++)
		{
			const StoredInstance* const instance = instances.Find(instance_index);
			if (instance == nullptr || is_skinned_by_mesh[instance->mesh.index])
			{
				continue;
			}

			const SurfaceType surface_type = surface_type_by_material[instance->material.index];
			(surface_type.is_transparent ? transparent_instances : opaque_instances).push_back({
				.instance_index = instance_index,
				.mesh_index = skinned_instance_count + instance->mesh.index,
				.surface_type = surface_type,
			});
		}
	}

	void DrawnInstances::UpdateBoxes(const Skinning& skinning)
	{
		size_t drawn_mesh = 0;
		for (const Skinning::Instance& skinned_instance : skinning.Instances())
		{
			meshes[drawn_mesh].box = skinned_instance.box;
			drawn_mesh++;
		}
	}
}

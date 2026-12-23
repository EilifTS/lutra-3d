#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Scene.h>
#include <lutra-math/Matrix.h>
#include <lutra-math/Vector.h>
#include <optional>
#include <string>
#include <vector>

namespace l3d
{
	/* What a file added to a scene. Nothing is visible until there are instances of it. */
	struct Model
	{
		/* Where everything is in the file, as instances that can be added to the scene */
		std::vector<Instance> parts{};

		std::vector<TextureHandle> textures{};
		std::vector<MaterialHandle> materials{};
		std::vector<MeshHandle> meshes{};

		/* The corners of a box around all the parts */
		lma::vec3 lower_corner{};
		lma::vec3 upper_corner{};
	};

	struct GltfResult
	{
		/* Empty if the file could not be loaded, in which case the scene is as it was */
		std::optional<Model> model{};

		/* Why there is no model */
		std::string error{};

		/* What is in the file that is not shown, or not as it should be */
		std::vector<std::string> warnings{};
	};

	/* Loads a .gltf or .glb file with PNG or JPG images. Only use it for files that you trust.

	   Skins, animations, transparency and mirrored parts are not supported, which gives warnings. */
	[[nodiscard]] GltfResult LoadGltf(Scene& scene, const std::string& path);

	/* Adds all the parts of the model, each with this transform on top of its own */
	std::vector<InstanceHandle> AddInstances(Scene& scene, const Model& model, const lma::mat4& transform);

	/* Removes everything that LoadGltf added. The instances have to be removed first. */
	void RemoveModel(Scene& scene, const Model& model);
}

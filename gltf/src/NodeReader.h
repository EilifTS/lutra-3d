#pragma once
#include <lutra-3d-gltf/Model.h>
#include <cgltf.h>
#include <map>
#include <optional>
#include <vector>

namespace l3d
{
	/* From the axes of the node to those of the model */
	lma::mat4 GetTransform(const cgltf_node& node);

	/* Reads the nodes of a file, and the skins and animations that move them. The file has to be validated by cgltf. */
	class NodeReader
	{
	public:
		explicit NodeReader(const cgltf_data& file);

		/* In the nodes that ReadNodes returns, which can be in another order than in the file */
		u32 GetIndex(const cgltf_node& node) const { return indices.at(&node); }

		std::vector<ModelNode> ReadNodes() const;

		/* Empty if there is not an inverse bind matrix for every joint */
		std::optional<ModelSkin> ReadSkin(const cgltf_skin& skin) const;

		/* Empty if there are keyframes that can not be read, or that are not in order */
		std::optional<ModelAnimation> ReadAnimation(const cgltf_animation& animation) const;

	private:
		void AddWithChildren(const cgltf_node& node);

		std::vector<const cgltf_node*> nodes{};
		std::map<const cgltf_node*, u32> indices{};
	};
}

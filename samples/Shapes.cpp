#include "Shapes.h"
#include <lutra-3d/Vertex.h>
#include <lutra-math/Types.h>
#include <array>
#include <cmath>
#include <vector>

/* Each quad has its corners in the order top left, top right, bottom left and bottom right, seen from the front */
static void add_quad(std::vector<u32>& indices, u32 top_left, u32 top_right, u32 bottom_left, u32 bottom_right)
{
	for (const u32 index : { top_left, bottom_left, bottom_right, top_left, bottom_right, top_right })
	{
		indices.push_back(index);
	}
}

l3d::MeshHandle AddSphere(l3d::Scene& scene)
{
	constexpr u32 ring_count = 32;
	constexpr u32 segment_count = 64;
	const float pi = static_cast<float>(lma::pi);

	std::vector<l3d::Vertex> vertices{};
	for (u32 ring = 0; ring <= ring_count; ring++)
	{
		const float angle_from_top = pi * static_cast<float>(ring) / ring_count;
		for (u32 segment = 0; segment <= segment_count; segment++)
		{
			const float angle_around = 2.0f * pi * static_cast<float>(segment) / segment_count;
			const lma::vec3 direction{
				std::sin(angle_from_top) * std::sin(angle_around),
				std::cos(angle_from_top),
				std::sin(angle_from_top) * std::cos(angle_around),
			};
			vertices.push_back({ .position = direction, .normal = direction });
		}
	}

	std::vector<u32> indices{};
	constexpr u32 vertices_per_ring = segment_count + 1;
	for (u32 ring = 0; ring < ring_count; ring++)
	{
		for (u32 segment = 0; segment < segment_count; segment++)
		{
			const u32 top_left = ring * vertices_per_ring + segment;
			const u32 bottom_left = top_left + vertices_per_ring;
			add_quad(indices, top_left, top_left + 1, bottom_left, bottom_left + 1);
		}
	}
	return scene.AddMesh(vertices, indices);
}

l3d::MeshHandle AddCube(l3d::Scene& scene)
{
	struct Face
	{
		lma::vec3 normal{};
		lma::vec3 up{};
	};
	const std::array<Face, 6> faces = { {
		{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } },
		{ { -1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } },
		{ { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
		{ { 0.0f, -1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
		{ { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f } },
		{ { 0.0f, 0.0f, -1.0f }, { 0.0f, 1.0f, 0.0f } },
	} };

	std::vector<l3d::Vertex> vertices{};
	std::vector<u32> indices{};
	for (const Face& face : faces)
	{
		const lma::vec3 right = lma::vec3::Cross(face.up, face.normal);
		const u32 top_left = static_cast<u32>(vertices.size());
		vertices.push_back({ .position = face.normal + face.up - right, .normal = face.normal });
		vertices.push_back({ .position = face.normal + face.up + right, .normal = face.normal });
		vertices.push_back({ .position = face.normal - face.up - right, .normal = face.normal });
		vertices.push_back({ .position = face.normal - face.up + right, .normal = face.normal });
		add_quad(indices, top_left, top_left + 1, top_left + 2, top_left + 3);
	}
	return scene.AddMesh(vertices, indices);
}

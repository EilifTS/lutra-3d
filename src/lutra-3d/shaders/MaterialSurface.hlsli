#ifndef LUTRA_3D_MATERIAL_SURFACE_HLSLI
#define LUTRA_3D_MATERIAL_SURFACE_HLSLI
#include "Brdf.hlsli"
#include "SurfaceTextures.hlsli"

// Turns a direction in a normal texture into one in the scene. The directions that the texture goes in come from how the
// texture coordinates change between pixels, so that vertices do not need tangents.
float3 TurnToSurface(float3 direction, float3 normal, float3 position, float2 texture_coordinates)
{
    const float3 position_dx = ddx(position);
    const float3 position_dy = ddy(position);
    const float2 coordinates_dx = ddx(texture_coordinates);
    const float2 coordinates_dy = ddy(texture_coordinates);

    const float3 along_dx = cross(position_dy, normal);
    const float3 along_dy = cross(normal, position_dx);
    const float side = dot(position_dx, along_dx) < 0.0 ? -1.0 : 1.0;
    const float3 right = side * (coordinates_dx.x * along_dx + coordinates_dy.x * along_dy);
    const float3 down = side * (coordinates_dx.y * along_dx + coordinates_dy.y * along_dy);

    const float largest_length_squared = max(dot(right, right), dot(down, down));
    const bool has_texture_coordinates = largest_length_squared > 0.0;
    if (!has_texture_coordinates)
    {
        return normal;
    }
    return normalize((direction.x * right - direction.y * down) * rsqrt(largest_length_squared) + direction.z * normal);
}

// Of the side of the triangle that is seen. The position changes evenly over a triangle, so two of its changes between pixels
// are directions along it.
float3 GetTriangleNormal(float3 relative_position)
{
    const float3 normal = normalize(cross(ddx(relative_position), ddy(relative_position)));

    // The order of the changes does not always tell the side. At the edge of a triangle that is seen from along it, the next
    // pixel can be past the horizon of its plane, which turns the change around.
    return dot(normal, relative_position) > 0.0 ? -normal : normal;
}

struct MaterialSurface
{
    Surface surface;
    float3 emissive;

    // Of the base color texture
    float alpha;
};

// The normal is that of the mesh. Only for pixel shaders, and not after a discard, since the pixels next to this one need it
// to pick a mip.
MaterialSurface SampleMaterial(Material material, float3 mesh_normal, float3 relative_position, float2 texture_coordinates, bool is_front)
{
    const float4 base_color = SampleTexture(material.base_color_texture, texture_coordinates);
    const float4 metallic_roughness = SampleTexture(material.metallic_roughness_texture, texture_coordinates);
    const float occlusion = SampleTexture(material.occlusion_texture, texture_coordinates).r;
    const float3 emissive = SampleTexture(material.emissive_texture, texture_coordinates).rgb;

    float3 normal = normalize(mesh_normal);
    if (material.is_flat != 0)
    {
        const float3 seen_normal = GetTriangleNormal(relative_position);
        normal = is_front ? seen_normal : -seen_normal;
    }
    if (material.normal_texture != no_texture)
    {
        float3 direction = 2.0 * SampleTexture(material.normal_texture, texture_coordinates).rgb - 1.0;
        direction.xy *= material.normal_scale;
        normal = TurnToSurface(direction, normal, relative_position, texture_coordinates);
    }

    MaterialSurface sampled;
    sampled.surface.normal = is_front ? normal : -normal;
    sampled.surface.base_color = material.base_color * base_color.rgb;
    sampled.surface.metallic = material.metallic * metallic_roughness.b;
    sampled.surface.roughness = material.roughness * metallic_roughness.g;
    sampled.surface.occlusion = lerp(1.0, occlusion, material.occlusion_strength);
    sampled.surface.dielectric_reflectance = usual_reflectance;
    sampled.surface.opacity = 1.0;
    sampled.emissive = material.emissive * emissive;
    sampled.alpha = base_color.a;
    return sampled;
}

#endif

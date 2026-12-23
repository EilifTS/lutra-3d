#ifndef LUTRA_3D_BRDF_HLSLI
#define LUTRA_3D_BRDF_HLSLI

static const float pi = 3.14159265;

struct Surface
{
    float3 normal;
    float3 base_color;
    float metallic;
    float roughness;
};

float3 DiffuseColor(Surface surface)
{
    return surface.base_color * (1.0 - surface.metallic);
}

// What is reflected when looking straight at the surface
float3 SpecularColor(Surface surface)
{
    const float dielectric_reflectance = 0.04;
    return lerp(dielectric_reflectance, surface.base_color, surface.metallic);
}

// The light that is reflected to the viewer from a light in one direction, with the GGX distribution, height correlated
// Smith visibility and Schlick's Fresnel
float3 ReflectDirectionalLight(Surface surface, float3 to_viewer, float3 to_light, float3 illuminance)
{
    const float n_dot_l = dot(surface.normal, to_light);
    if (n_dot_l <= 0.0)
    {
        return 0.0;
    }

    const float3 half_vector = normalize(to_viewer + to_light);
    const float n_dot_v = max(dot(surface.normal, to_viewer), 1e-4);
    const float n_dot_h = saturate(dot(surface.normal, half_vector));
    const float v_dot_h = saturate(dot(to_viewer, half_vector));

    // The reflection of the sun gets too small and bright to draw on a perfect mirror
    const float smallest_roughness = 0.045;
    const float alpha = pow(max(surface.roughness, smallest_roughness), 2.0);
    const float alpha_squared = alpha * alpha;

    const float distribution_divisor = n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
    const float distribution = alpha_squared / (pi * distribution_divisor * distribution_divisor);

    const float shadowing = n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0 - alpha_squared) + alpha_squared);
    const float masking = n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0 - alpha_squared) + alpha_squared);
    const float visibility = 0.5 / (shadowing + masking);

    const float3 specular_color = SpecularColor(surface);
    const float3 fresnel = specular_color + (1.0 - specular_color) * pow(1.0 - v_dot_h, 5.0);

    const float3 diffuse = (1.0 - fresnel) * DiffuseColor(surface) / pi;
    const float3 specular = distribution * visibility * fresnel;
    return (diffuse + specular) * illuminance * n_dot_l;
}

// The scale and offset of the specular color, for light that comes from everywhere. This is the approximation from
// "Physically Based Shading on Mobile" by Brian Karis.
float2 IntegrateEnvironmentBrdf(float roughness, float n_dot_v)
{
    const float4 r = roughness * float4(-1.0, -0.0275, -0.572, 0.022) + float4(1.0, 0.0425, 1.04, -0.04);
    const float a = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    return float2(-1.04, 1.04) * a + r.zw;
}

// The light that is reflected to the viewer from a sky with the same color everywhere. Light that bounces several times
// within a rough surface is included, as in "A Multiple-Scattering Microfacet Model for Real-Time Image-based Lighting"
// by Carmelo Fdez-Aguera, so that a white surface is exactly as bright as the sky.
float3 ReflectUniformSky(Surface surface, float3 to_viewer, float3 sky_color)
{
    const float n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float2 scale_and_offset = IntegrateEnvironmentBrdf(surface.roughness, n_dot_v);
    const float3 specular_color = SpecularColor(surface);

    const float3 single_bounce = specular_color * scale_and_offset.x + scale_and_offset.y;
    const float missing_energy = 1.0 - (scale_and_offset.x + scale_and_offset.y);
    const float3 average_fresnel = specular_color + (1.0 - specular_color) / 21.0;
    const float3 more_bounces = single_bounce * average_fresnel / (1.0 - average_fresnel * missing_energy) * missing_energy;

    const float3 specular = single_bounce + more_bounces;
    const float3 diffuse = (1.0 - specular) * DiffuseColor(surface);
    return (diffuse + specular) * sky_color;
}

#endif

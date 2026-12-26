#ifndef LUTRA_3D_BRDF_HLSLI
#define LUTRA_3D_BRDF_HLSLI

static const float pi = 3.14159265;

// Of most things that are not metals
static const float usual_reflectance = 0.04;

struct Surface
{
    float3 normal;
    float3 base_color;
    float metallic;
    float roughness;

    // What is reflected when looking straight at it, unless it is a metal
    float dielectric_reflectance;

    // How much of the light from the surroundings reaches it
    float occlusion;

    // How much of the light that gets into it comes out again on this side. The rest goes through it.
    float opacity;
};

float3 DiffuseColor(Surface surface)
{
    return surface.opacity * surface.base_color * (1.0 - surface.metallic);
}

// What is reflected when looking straight at the surface
float3 SpecularColor(Surface surface)
{
    return lerp(surface.dielectric_reflectance, surface.base_color, surface.metallic);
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

// The direction that most of the reflected light comes from. Rough surfaces reflect less at low angles, which moves it
// towards the normal, as in "Moving Frostbite to Physically Based Rendering" by Sebastien Lagarde and Charles de Rousiers.
float3 GetMainReflection(Surface surface, float3 to_viewer)
{
    const float smoothness = 1.0 - surface.roughness;
    const float share_of_mirror = smoothness * (sqrt(smoothness) + surface.roughness);
    return normalize(lerp(surface.normal, reflect(-to_viewer, surface.normal), share_of_mirror));
}

// The shares of the light from everywhere around a surface that are reflected before they get into it
struct SpecularShares
{
    float3 single_bounce;

    // What bounces several times within a rough surface, as in "A Multiple-Scattering Microfacet Model for Real-Time
    // Image-based Lighting" by Carmelo Fdez-Aguera
    float3 more_bounces;
};

SpecularShares GetSpecularShares(Surface surface, float3 to_viewer)
{
    const float n_dot_v = saturate(dot(surface.normal, to_viewer));
    const float2 scale_and_offset = IntegrateEnvironmentBrdf(surface.roughness, n_dot_v);
    const float3 specular_color = SpecularColor(surface);

    SpecularShares shares;
    shares.single_bounce = specular_color * scale_and_offset.x + scale_and_offset.y;
    const float missing_energy = 1.0 - (scale_and_offset.x + scale_and_offset.y);
    const float3 average_fresnel = specular_color + (1.0 - specular_color) / 21.0;
    shares.more_bounces = shares.single_bounce * average_fresnel / (1.0 - average_fresnel * missing_energy) * missing_energy;
    return shares;
}

// The light that is reflected to the viewer from everywhere around the surface. No light is lost, so a white surface is
// exactly as bright as surroundings with the same color everywhere.
float3 ReflectSurroundings(Surface surface, float3 to_viewer, float3 reflected_light, float3 diffuse_light)
{
    const SpecularShares specular = GetSpecularShares(surface, to_viewer);
    const float3 diffuse = (1.0 - specular.single_bounce - specular.more_bounces) * DiffuseColor(surface);
    return specular.single_bounce * reflected_light + (specular.more_bounces + diffuse) * diffuse_light;
}

#endif

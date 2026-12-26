#ifndef LUTRA_3D_MOTION_HLSLI
#define LUTRA_3D_MOTION_HLSLI

// For what can not be found in the last image, so that antialiasing only uses this one
static const float2 motion_from_outside_of_the_image = 2.0;

// From where something is in the image to where it was in the last one, as a share of the size of the image. The positions
// are the x, y and w of the clip positions.
float2 GetMotion(float3 position, float3 previous_position)
{
    const bool was_behind_camera = previous_position.z <= 0.0;
    return was_behind_camera ? motion_from_outside_of_the_image : 0.5 * (previous_position.xy / previous_position.z - position.xy / position.z);
}

#endif

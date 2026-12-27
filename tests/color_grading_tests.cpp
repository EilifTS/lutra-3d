#include <gtest/gtest.h>
#include "SceneRendering.h"

namespace
{
	const Pixel white{ 255, 255, 255, 255 };

	/* Looks at a sky with one color. What it looks like without color grading is given by RenderSky. */
	struct GradedSkyTest : SceneTest
	{
		explicit GradedSkyTest(const lma::vec3& color)
		{
			scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform(color) };
		}
	};
}

TEST(ColorGrading, ByDefault_ChangesNothing)
{
	GradedSkyTest test({ 0.5f, 0.4f, 0.3f });

	const Pixel pixel = test.Render().Middle();

	/* The tone mapping takes 0.04 from these, and the rest is encoded as sRGB */
	const Pixel only_tone_mapped{ 181, 162, 139, 255 };
	ExpectNear(pixel, only_tone_mapped, 1);
}

TEST(ColorGrading, Tint_MultipliesEachColor)
{
	GradedSkyTest test({ 0.2f, 0.4f, 0.6f });
	test.camera.color_grading.tint = { 2.0f, 1.0f, 0.5f };

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 0.4f, 0.4f, 0.3f }), 1);
}

TEST(ColorGrading, Contrast_KeepsMiddleGrey)
{
	const lma::vec3 middle_grey{ 0.18f, 0.18f, 0.18f };
	GradedSkyTest test(middle_grey);
	test.camera.color_grading.contrast = 3.0f;

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky(middle_grey), 1);
}

TEST(ColorGrading, Contrast_MakesBrightBrighterAndDarkDarker)
{
	GradedSkyTest test({ 2.0f * 0.18f, 0.18f, 0.5f * 0.18f });
	test.camera.color_grading.contrast = 2.0f;

	const Pixel pixel = test.Render().Middle();

	ExpectNear(pixel, test.RenderSky({ 4.0f * 0.18f, 0.18f, 0.25f * 0.18f }), 1);
}

TEST(ColorGrading, WithoutSaturation_IsGreyAndEquallyBright)
{
	GradedSkyTest test({ 0.2f, 0.4f, 0.6f });
	test.camera.color_grading.saturation = 0.0f;

	const Pixel pixel = test.Render().Middle();

	const float luminance = 0.2126f * 0.2f + 0.7152f * 0.4f + 0.0722f * 0.6f;
	ExpectNear(pixel, test.RenderSky({ luminance, luminance, luminance }), 1);
}

TEST(ColorGrading, MoreSaturation_MovesAwayFromGreyUntilNothingIsLeft)
{
	GradedSkyTest test({ 0.5f, 0.3f, 0.1f });
	test.camera.color_grading.saturation = 2.0f;

	const Pixel pixel = test.Render().Middle();

	const float luminance = 0.2126f * 0.5f + 0.7152f * 0.3f + 0.0722f * 0.1f;
	ExpectNear(pixel, test.RenderSky({ 1.0f - luminance, 0.6f - luminance, 0.0f }), 1);
}

TEST(ColorGrading, StrongSettingsInVeryBrightLight_StayWhite)
{
	GradedSkyTest test({ 60000.0f, 50000.0f, 40000.0f });
	test.camera.color_grading = { .contrast = 10.0f, .saturation = 5.0f };

	const Pixel pixel = test.Render().Middle();

	EXPECT_EQ(pixel, white);
}

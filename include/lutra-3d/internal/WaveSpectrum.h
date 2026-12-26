/* How steep the waves of each length are. The shaders make the waves from it, and the renderer works out what all of them
   add up to, so this is for both HLSL and C++. */
#pragma once
#include <lutra-3d/internal/BufferLayouts.h>

#ifdef __cplusplus
#include <cmath>

namespace l3d::gpu
{
	using std::exp;
#endif

	/* The large waves fade out where they are this many times shorter than the longest ones */
	static const float shortest_large_wave = 5.0f;

	/* The variance of the slope for waves around this length, for each factor of e. The waves of a wind that has blown for long
	   are about equally steep up to a length, where they fade out like this. It is the spectrum by Pierson and Moskowitz. */
	inline float GetSlopeVariance(WaveSpectrum spectrum, float wave_number)
	{
		const float large_share = wave_number / spectrum.large_wave_number;
		const float shortness = large_share / shortest_large_wave;
		const float wind_share = wave_number / spectrum.wind_wave_number;
		return spectrum.large_slope_variance * exp(-1.25f / (large_share * large_share) - shortness * shortness)
			+ spectrum.wind_slope_variance * exp(-1.25f / (wind_share * wind_share));
	}

	/* The shortest waves, of about a centimeter, move so far between two images that they would only flicker. They make the
	   surface rougher instead. */
	inline float GetDrawnShare(float wave_number)
	{
		const float share_of_largest = wave_number / 500.0f;
		return exp(-share_of_largest * share_of_largest);
	}

#ifdef __cplusplus
}
#endif

#pragma once

namespace l3d
{
	/* When a Renderer or Scene creates its pipelines, which takes some time for each of them */
	enum class PipelineCreation
	{
		AtOnce,

		/* Starts faster, but the first image with an effect takes longer, which is seen as a stutter. This is for programs
		   that render a few images and do not use every effect, such as tests. The graphics context has to outlive the
		   renderer and scene, and can not be moved. */
		OnFirstUse,
	};
}

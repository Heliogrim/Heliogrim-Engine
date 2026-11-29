#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	struct SceneDraw {
		nmpt<const graphics::VertexBufferView> vertices;
		nmpt<const graphics::IndexBufferView> indices;
		u32 indexCount;
		u32 instance;
		EffectRef material;
	};

	// shortcut: the caller fills this per frame until the v2 scene-view owner exists (Task 17), then it comes from the render scene
	struct SceneInputs {
		math::mat4 view;
		math::mat4 projection;
		math::fvec3 lightDirection;
		Vector<SceneDraw> draws;
		/** Model matrices in the imported `sceneInstances`, the one size source for every block importing it. */
		u32 instanceCount;
	};

	/** The persistent target-relative scene images every scene block shares. */
	struct SceneTargets {
		ResourceHandle color;
		ResourceHandle depth;
	};

	/**
	 * Declares `sceneColor` (persistent, in the caller's format) and `sceneDepth` (transient, cleared to 1) with one fixed description each.
	 * Every scene block calls this so the declarations merge exactly; `sceneColor` rests sampled for the end block.
	 */
	[[nodiscard]] SceneTargets declareSceneTargets(ref<BlockBuilder> builder_, const vk::Format colorFormat_);

	/** Imports `sceneInstances`, the `inputs_.instanceCount` model matrices the shaders read as `model`. */
	[[nodiscard]] ResourceHandle importSceneInstances(ref<BlockBuilder> builder_, ref<const SceneInputs> inputs_);
}

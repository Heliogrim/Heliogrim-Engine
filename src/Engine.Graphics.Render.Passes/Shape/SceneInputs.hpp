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

	struct SceneInputs {
		math::mat4 view;
		math::mat4 projection;
		math::fvec3 lightDirection;
		Vector<SceneDraw> draws;
		/** Model matrices in the imported `sceneInstances`, the one size source for every block importing it. */
		u32 instanceCount;
		/**
		 * The changed instance ranges `sceneInstancesUpload` writes; the spans are borrowed from the pool and read only while the frame
		 * records; the source drops them once the frame rendered or failed.
		 */
		graphics::SparseInstancePooled<math::mat4>::InstanceUploads instanceUploads {};
		/** The changed light ranges `sceneLightsUpload` writes, borrowed the same way. */
		graphics::SparseInstancePooled<graphics::GlslLight>::InstanceUploads lightUploads {};
		/** The sun's cascades for this frame; zero without a sun. Bodies copy them into the slot's upload arena at record time. */
		graphics::GlslDirectionalShadow sunShadow {};
		/** The scene's light count for this frame. Bodies copy it into the slot's upload arena at record time. */
		graphics::GlslSceneLightInfo lightInfo {};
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

	/**
	 * Imports `sceneInstances`, the `inputs_.instanceCount` model matrices the shaders read as `model`.
	 * The first import in a declaration also declares the `sceneInstancesUpload` transfer pass, so it precedes every reader.
	 */
	[[nodiscard]] ResourceHandle importSceneInstances(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_);

	/** Imports `sceneLights`, the `GlslLight` slots the shaders read as `lights`, and declares their upload before any reader. */
	[[nodiscard]] ResourceHandle importSceneLights(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_);

	/**
	 * Declares `sceneLightsUpload` writing `inputs_.lightUploads` into `lights_` unless declared; call it right after importing
	 * `sceneLights`, before any reader.
	 */
	void declareSceneLightUpload(ref<BlockBuilder> builder_, const ResourceHandle lights_, const nmpt<const SceneInputs> inputs_);
}

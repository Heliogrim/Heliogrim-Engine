#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import std;
#endif

namespace hg::engine::render::graph {
	/** Import names in the order of `graphics::scene::SceneTable`. */
	inline constexpr std::array<StringView, graphics::scene::sceneTableCount> sceneTableImports {
		"sceneInstanceTransform",
		"sceneInstancePrevious",
		"sceneInstanceStamps",
		"sceneInstanceRefs",
		"sceneInstanceBlocks",
		"sceneEscapedInstances",
		"sceneCounts",
		"sceneCullClasses"
	};

	/** Import names in the order of `graphics::DeviceTable`. */
	inline constexpr std::array<StringView, graphics::deviceTableCount> geometryTableImports {
		"geometryEntries",
		"geometrySections",
		"geometryCullClasses",
		"geometryMaterialSlots"
	};

	inline constexpr StringView sceneScatterEntriesImport = "sceneScatterEntries";

	/** Appended to a table's import name for its growth source. */
	inline constexpr StringView tableSourceSuffix = "Source";

	struct SceneTableInputs {
		graphics::scene::SceneUploads scene;
		graphics::TableUploads geometry;

		/** Set by the `scene::scatter` body, a skipped pass does not; the caller resets it before each frame. */
		bool scattered = false;
	};

	/** Null if the embedded shader does not parse. */
	[[nodiscard]] EffectRef makeSceneScatterEffect();

	/**
	 * Imports every table and its growth source and declares `sceneTableCopy`, `sceneTableUpload` and `scene::scatter`, in that order.
	 * `inputs_` keeps its address as long as the compiled graph lives.
	 */
	void declareSceneTableUpload(ref<BlockBuilder> builder_, EffectRef scatter_, const nmpt<SceneTableInputs> inputs_);

	/**
	 * The imports for one batch, keyed by the names above, identity = generation.
	 * Leaves out tables without a buffer; the renderer rejects a frame with a missing import.
	 */
	void importSceneTables(ref<const SceneTableInputs> inputs_, ref<ImportMap> imports_);
}

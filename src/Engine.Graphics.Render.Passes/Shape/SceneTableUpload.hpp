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
		"sceneCullClasses",
		"sceneDrawSlots",
		"sceneSlotIndex",
		"sceneSlotBins"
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

		/** The same for the `scene::blockBounds` body. */
		bool bounded = false;

		/**
		 * Moves per scatter dispatch, below the 128 MiB minimum of `maxStorageBufferRange` at 72 B per entry; multiples of
		 * 32 entries keep the bind offset aligned. Only tests lower it, to get several dispatches from few moves.
		 */
		u32 entriesPerDispatch = 1u << 20u;
	};

	/**
	 * Scene tables first, then geometry, so no uploaded instance names a missing entry. Gives the first back if the second throws.
	 * A batch skipped on either side holds the other back too.
	 */
	[[nodiscard]] SceneTableInputs takeSceneTables(
		ref<graphics::scene::GpuSceneTables> scene_,
		ref<graphics::GeometryTables> geometry_
	);

	[[nodiscard]] SceneTableInputs takeSceneTables(
		ref<graphics::scene::GpuSceneTables> scene_,
		ref<graphics::GeometryTables> geometry_,
		graphics::TableAllocate geometryAllocate_
	);

	[[nodiscard]] SceneTableInputs takeSceneTables(
		ref<graphics::scene::GpuSceneTables> scene_,
		ref<graphics::GeometryTables> geometry_,
		graphics::TableAllocate sceneAllocate_,
		graphics::TableAllocate geometryAllocate_
	);

	/** Requeues both instead, and returns false, when a compute pass with work did not run with a pipeline. */
	// noexcept: a throw between the two accepts would leave half a batch open, and the frame is already submitted
	bool acceptSceneTables(
		ref<graphics::scene::GpuSceneTables> scene_,
		ref<graphics::GeometryTables> geometry_,
		mref<SceneTableInputs> inputs_
	) noexcept;

	void requeueSceneTables(
		ref<graphics::scene::GpuSceneTables> scene_,
		ref<graphics::GeometryTables> geometry_,
		mref<SceneTableInputs> inputs_
	);

	/** Null if the embedded shader does not parse. */
	[[nodiscard]] EffectRef makeSceneScatterEffect();

	/** Null if the embedded shader does not parse. */
	[[nodiscard]] EffectRef makeSceneBlockBoundsEffect();

	/**
	 * Imports every table and its growth source and declares `sceneTableCopy`, `sceneTableUpload`, `scene::scatter` and
	 * `scene::blockBounds`, in that order.
	 * `inputs_` keeps its address as long as the compiled graph lives.
	 */
	void declareSceneTableUpload(
		ref<BlockBuilder> builder_,
		EffectRef scatter_,
		EffectRef blockBounds_,
		const nmpt<SceneTableInputs> inputs_
	);

	/**
	 * The imports for one batch, keyed by the names above, identity = generation.
	 * Leaves out tables without a buffer; the renderer rejects a frame with a missing import.
	 */
	void importSceneTables(ref<const SceneTableInputs> inputs_, ref<ImportMap> imports_);
}

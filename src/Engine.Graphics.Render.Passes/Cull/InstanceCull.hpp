#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Scene.Gpu;
#endif

namespace hg::engine::render::graph {
	inline constexpr StringView cullViews = "cullViews";
	inline constexpr StringView cullViewRanges = "cullViewRanges";
	inline constexpr StringView cullRoots = "cullRoots";
	inline constexpr StringView cullEscapedNodes = "cullEscapedNodes";
	/** One `DrawCursor` per view, shared by all batches. */
	inline constexpr StringView cullDrawCursors = "cullDrawCursors";
	/** Pairs per draw slot, the ranges of all views after each other. */
	inline constexpr StringView cullSlotCounts = "cullSlotCounts";
	/** One `CullCounters` per view record; only declared with `CullChecks::eCount`. */
	inline constexpr StringView cullCounters = "cullCounters";
	/** One bit per view record and instance slot; only declared with `CullChecks::eCount`. */
	inline constexpr StringView cullSeen = "cullSeen";
	/** The batch index is appended to these three. */
	inline constexpr StringView cullLeaves = "cullLeaves";
	inline constexpr StringView cullArgs = "cullArgs";
	/** The `DrawPair`s of a batch, one part per view. */
	inline constexpr StringView cullPairs = "cullPairs";

	/** Answers `SizeRule::countName` for the buffers of `declareInstanceCull`; 0 for any other name. */
	[[nodiscard]] u64 instanceCullCount(ref<const graphics::scene::CullInputs> inputs_, const StringView name_) noexcept;

	/** As many elements as `instanceCullCount` or `drawGenerationCount` answers, at least `capacity_`. */
	[[nodiscard]] SizeRule cullCountRule(const u64 stride_, const StringView countName_, const u64 capacity_);

	/** The effect of `cull::nodes`; null if its shader does not parse. */
	[[nodiscard]] EffectRef makeCullNodesEffect();

	enum class CullChecks : u8 {
		eNone,
		/** Dev checks: rejection counters, the uniqueness of the visible instances and the bounds of their sections. */
		eCount
	};

	/** What keeps the draw lists consistent. Tests remove one to show that they notice it. */
	enum class DrawGuard : u8 {
		eNone,
		/** A pair takes its rank only after it got its items. */
		eItemsBeforeRank,
		/** The scatter stops at the last pair of its phase. */
		eScatterEnd
	};

	/** Null if its shader does not parse. */
	[[nodiscard]] EffectRef makeCullInstancesEffect(
		const CullChecks checks_ = CullChecks::eNone,
		const DrawGuard removed_ = DrawGuard::eNone
	);

	/** The scene tables the cull passes read. */
	struct CullSceneTables {
		ResourceHandle blocks {};
		ResourceHandle transforms {};
		ResourceHandle refs {};
		ResourceHandle escapedInstances {};
		ResourceHandle geometryEntries {};
		ResourceHandle geometrySections {};
		ResourceHandle geometryClasses {};
		ResourceHandle cullClasses {};
		ResourceHandle slotIndex {};
		ResourceHandle slotBins {};
	};

	/** What the draw generation reads. */
	struct CullOutputs {
		ResourceHandle ranges {};
		ResourceHandle cursors {};
		ResourceHandle slotCounts {};
		/** One per batch. */
		Vector<ResourceHandle> pairs {};
	};

	/** `inputs_` keeps its address as long as the compiled graph lives. `checks_` matches the one of `instances_`. */
	CullOutputs declareInstanceCull(
		ref<BlockBuilder> builder_,
		const u32 batchCount_,
		ref<const CullSceneTables> tables_,
		EffectRef nodes_,
		EffectRef instances_,
		const nmpt<const graphics::scene::CullInputs> inputs_,
		const CullChecks checks_ = CullChecks::eNone
	);
}

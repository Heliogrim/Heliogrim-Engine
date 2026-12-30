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
	/** One `VisibleCount` per view, shared by all batches. */
	inline constexpr StringView cullVisibleCounts = "cullVisibleCounts";
	/** One `CullCounters` per view record; only declared with `CullChecks::eCount`. */
	inline constexpr StringView cullCounters = "cullCounters";
	/** One bit per view record and instance slot; only declared with `CullChecks::eCount`. */
	inline constexpr StringView cullSeen = "cullSeen";
	/** The batch index is appended to these three. */
	inline constexpr StringView cullLeaves = "cullLeaves";
	inline constexpr StringView cullArgs = "cullArgs";
	inline constexpr StringView cullVisible = "cullVisible";

	/** Answers `SizeRule::countName` for the buffers of `declareInstanceCull`; 0 for any other name. */
	[[nodiscard]] u64 instanceCullCount(ref<const graphics::scene::CullInputs> inputs_, const StringView name_) noexcept;

	/** The effect of `cull::nodes`; null if its shader does not parse. */
	[[nodiscard]] EffectRef makeCullNodesEffect();

	enum class CullChecks : u8 {
		eNone,
		/** Dev checks: rejection counters and the uniqueness of the visible entries. */
		eCount
	};

	/** Null if its shader does not parse. */
	[[nodiscard]] EffectRef makeCullInstancesEffect(const CullChecks checks_ = CullChecks::eNone);

	/** The scene tables the cull passes read. */
	struct CullSceneTables {
		ResourceHandle blocks {};
		ResourceHandle transforms {};
		ResourceHandle refs {};
		ResourceHandle escapedInstances {};
		ResourceHandle geometryEntries {};
		ResourceHandle geometryClasses {};
		ResourceHandle cullClasses {};
	};

	/** `inputs_` keeps its address as long as the compiled graph lives. `checks_` matches the one of `instances_`. */
	void declareInstanceCull(
		ref<BlockBuilder> builder_,
		const u32 batchCount_,
		ref<const CullSceneTables> tables_,
		EffectRef nodes_,
		EffectRef instances_,
		const nmpt<const graphics::scene::CullInputs> inputs_,
		const CullChecks checks_ = CullChecks::eNone
	);
}

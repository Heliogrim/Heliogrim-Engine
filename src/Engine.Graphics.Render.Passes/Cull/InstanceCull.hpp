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
	/** The batch index is appended to these three. */
	inline constexpr StringView cullLeaves = "cullLeaves";
	inline constexpr StringView cullArgs = "cullArgs";
	inline constexpr StringView cullVisible = "cullVisible";

	/** Answers `SizeRule::countName` for the buffers of `declareInstanceCull`; 0 for any other name. */
	[[nodiscard]] u64 instanceCullCount(ref<const graphics::scene::CullInputs> inputs_, const StringView name_) noexcept;

	/** The effect of `cull::nodes`; null if its shader does not parse. */
	[[nodiscard]] EffectRef makeCullNodesEffect();

	/** `inputs_` keeps its address as long as the compiled graph lives. */
	void declareInstanceCull(
		ref<BlockBuilder> builder_,
		const u32 batchCount_,
		const ResourceHandle blocks_,
		EffectRef nodes_,
		const nmpt<const graphics::scene::CullInputs> inputs_
	);
}

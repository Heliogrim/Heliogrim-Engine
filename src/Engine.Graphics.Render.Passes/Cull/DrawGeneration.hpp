#pragma once

#include "InstanceCull.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Scene.Gpu;
import std;
#endif

namespace hg::engine::render::graph {
	inline constexpr StringView drawBins = "drawBins";
	/** One `DrawPhaseEnds` per view. */
	inline constexpr StringView drawPhases = "drawPhases";
	/** The `DrawRecord`s of a batch, its index is appended; a view's part is that of its pairs. */
	inline constexpr StringView drawRecords = "drawRecords";
	/** The phase index is appended to these. They hold the views of all batches. */
	inline constexpr StringView drawSlotFirsts = "drawSlotFirsts";
	inline constexpr StringView drawCommands = "drawCommands";
	inline constexpr StringView drawCounts = "drawCounts";
	inline constexpr StringView drawGroupSums = "drawGroupSums";
	inline constexpr StringView drawBinStarts = "drawBinStarts";
	inline constexpr StringView drawScatterArgs = "drawScatterArgs";

	/** Answers `SizeRule::countName` for the buffers of `declareDrawBuffers`; 0 for any other name. */
	[[nodiscard]] u64 drawGenerationCount(ref<const graphics::scene::CullInputs> inputs_, const StringView name_) noexcept;

	struct DrawEffects {
		/** The three steps of `cmd::scan`. */
		EffectRef starts {};
		EffectRef sums {};
		EffectRef commands {};
		EffectRef scatter {};
	};

	/** An effect is null if its shader does not parse. */
	[[nodiscard]] DrawEffects makeDrawEffects(const DrawGuard removed_ = DrawGuard::eNone);

	struct DrawTables {
		ResourceHandle drawSlots {};
		ResourceHandle geometrySections {};
	};

	struct DrawPhaseBuffers {
		/** Absolute index of the first record of every slot. */
		ResourceHandle slotFirsts {};
		/** `DrawCommand`s, those of a bin start at its first slot and have no gaps. */
		ResourceHandle commands {};
		ResourceHandle counts {};
		ResourceHandle groupSums {};
		ResourceHandle binStarts {};
		ResourceHandle scatterArgs {};
	};

	struct DrawBuffers {
		ResourceHandle bins {};
		ResourceHandle phaseEnds {};
		/** One per batch. */
		Vector<ResourceHandle> records {};
		Vector<DrawPhaseBuffers> phases {};
	};

	/** Declares the buffers of all batches and phases and `cmd::prepare`, which fills them once per frame. */
	[[nodiscard]] DrawBuffers declareDrawBuffers(
		ref<BlockBuilder> builder_,
		const u32 batchCount_,
		const u32 phaseCount_,
		const nmpt<const graphics::scene::CullInputs> inputs_
	);

	/**
	 * Turns the pairs a phase appended into commands and records: three passes `cmd::scan` and one `cmd::scatter`.
	 * `cull_.slotCounts` holds the counts of this phase only. Phases of a batch run in order.
	 */
	void declareDrawGeneration(
		ref<BlockBuilder> builder_,
		const u32 batch_,
		const u32 phase_,
		ref<const CullOutputs> cull_,
		ref<const DrawTables> tables_,
		ref<const DrawBuffers> buffers_,
		ref<const DrawEffects> effects_,
		const nmpt<const graphics::scene::CullInputs> inputs_
	);
}

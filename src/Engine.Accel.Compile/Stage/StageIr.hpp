#pragma once

#include "../Module/ModuleTargetStage.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	class EffectProfile;
	class EffectSpecification;
}

namespace hg::engine::accel {
	/**
	 * The SPIR-V execution stage an IR entry kind is compiled as.
	 */
	[[nodiscard]] ModuleTargetStage toModuleTargetStage(lang::ir::EntryKind entry_) noexcept;

	/**
	 * Resolves one IR stage: merges the profile modules' ir and the stage ir (in that order), fixes the profile
	 * toggles, resolves, slices to the specification's target symbols (empty: all) and checks the contract. Layout
	 * and lowering need the other stages: see `composePipelineIr`. The result is cached by content, so a hit is a
	 * key computation and one lookup; no module is merged or resolved again.
	 *
	 * - The specification's target symbols apply to the export stage only (`exportStage_`, the last stage of the
	 *   effect, which may be a legacy text stage); other stages keep all their outputs.
	 * - Profile modules without ir are legacy text and are skipped (with a warning when they hold text).
	 * - Vertex offsets for lowering come from the stage intermediate: inbound variables carrying both a
	 *   SymbolId and a VkBindLocation annotation.
	 * - The specification's stage contract (`stageContract()`) provides bindings to every stage and requires outputs
	 *   of the export stage only; its ids, classes and type names are part of the variant key, its locations are not.
	 *   Without one the stage provides every bind input itself and requires nothing, so only a missing bind class and
	 *   unknown target symbols fail.
	 */
	[[nodiscard]] std::expected<smr<const lang::ir::Resolved>, lang::ir::Diagnostics> resolveStageIr(
		ref<const lang::Intermediate> stage_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		ref<const StageFlagBits> flags_,
		ref<lang::ir::VariantCache> cache_,
		bool exportStage_ = true
	);

	/**
	 * The content key `composePipelineIr` caches a pipeline under: each stage's variant key (the last one sliced to
	 * the effect's exports only if `exportLast_`), the follow mask and the tier. Hashes the stage inputs only; nothing
	 * is resolved, so it is cheap on a hit and fails only on an empty or inconsistent stage list.
	 */
	[[nodiscard]] std::expected<lang::ir::PipelineKey, lang::ir::Diagnostics> pipelineKeyOf(
		const std::span<const lang::Intermediate* const> stages_,
		const std::span<const StageFlagBits> flags_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		bool exportLast_ = true,
		std::span<const u8> follows_ = {},
		lang::ir::Tier tier_ = lang::ir::Tier::eBuild
	);

	/**
	 * Composes the IR stages of one pipeline, in stage order: resolves each (`resolveStageIr`; the last stage is the
	 * export stage only if `exportLast_`, i.e. it is also the effect's last stage), lays all of them out in one pass (ids shared by stages get one slot, spec constants are
	 * numbered once per pipeline) and lowers each with that layout. The layout and the lowered stages are cached by
	 * the stages' variant keys in `layouts_`, so a hit lays out and lowers nothing. Returns one derivat per stage,
	 * owning a copy of its lowered intermediate. `pipeline_`, when given, receives the resolved pipeline (for
	 * `appendBindLayout`). `follows_[i]` (empty: all true) says stage i directly follows stage i-1 in the effect;
	 * the stage-chain check skips a pair separated by a legacy text stage. `tier_` is the SPIR-V emission depth.
	 */
	[[nodiscard]] std::expected<Vector<smr<StageDerivat>>, lang::ir::Diagnostics> composePipelineIr(
		std::span<const lang::Intermediate* const> stages_,
		std::span<const StageFlagBits> flags_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		ref<lang::ir::VariantCache> cache_,
		ref<lang::ir::PipelineLayoutCache> layouts_,
		smr<const lang::ir::ResolvedPipeline>* pipeline_ = nullptr,
		bool exportLast_ = true,
		std::span<const u8> follows_ = {},
		lang::ir::Tier tier_ = lang::ir::Tier::eDev
	);

	/**
	 * The artifact of a composed pipeline (`flags_[i]` is stage i of `pipeline_`): SPIR-V and interface per stage, the
	 * layout as the sorted union of the stages' slots (bind types by class), the merged push ranges, the pipeline's
	 * spec constants and the vertex input read from the lowered vertex stage. Fails (and runs `isValidArtifact` last) when a
	 * flag disagrees with its interface, a slot has no or conflicting classes, or a vertex input has no location or format.
	 */
	[[nodiscard]] std::expected<PipelineArtifact, lang::ir::Diagnostics> artifactOf(
		ref<const lang::ir::ResolvedPipeline> pipeline_,
		const std::span<const StageFlagBits> flags_
	);

	/**
	 * Builds the bind layout of a composed pipeline from all its stages at once (`derivats_[i]` is stage i of
	 * `pipeline_`): groups are descriptor sets, the union of the stages' slots sorted by (set, binding), each symbol
	 * taken from the first stage declaring it. Push ranges carry the flags of the stages using them. The pipeline
	 * compiler numbers bindings by position in the group, so an error is returned when a set has a gap, i.e. an
	 * element's position is not the slot's binding.
	 */
	[[nodiscard]] lang::ir::Diagnostics appendBindLayout(
		ref<const lang::ir::ResolvedPipeline> pipeline_,
		std::span<const smr<StageDerivat>> derivats_,
		ref<BindLayout> layout_
	);
}

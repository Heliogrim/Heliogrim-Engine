#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::engine::accel {
	class EffectProfile;
	class EffectSpecification;
}

namespace hg::engine::accel {
	/** Hands every warning of a lowered stage to `sink_`, with a note that names the shader. */
	void reportLoweringWarnings(
		ref<const lang::Intermediate> lowered_,
		const StringView shader_,
		ref<engine::diag::DiagnosticSink> sink_
	);

	/**
	 * Resolves one IR stage: merges the profile modules' ir and the stage ir (in that order), fixes the profile
	 * toggles, resolves, slices to the specification's target symbols (empty: all) and checks the contract. Layout
	 * and lowering need the other stages: see `composePipelineIr`. The result is cached by content, so a hit is a
	 * key computation and one lookup; no module is merged or resolved again.
	 *
	 * - The specification's target symbols apply to the export stage only (`exportStage_`, the last stage of the
	 *   effect, which may be a legacy text stage); other stages keep all their outputs.
	 * - `material_` (may be null) is merged between profile modules and stage, if it has a body for a function that
	 *   these declare and give no body, or only redefinable ones. Otherwise neither result nor key sees it.
	 * - Profile modules without ir are legacy text and are skipped (with a warning when they hold text).
	 * - Vertex offsets for lowering come from the stage intermediate: inbound variables carrying both a
	 *   SymbolId and a VkBindLocation annotation.
	 * - The specification's stage contract (`stageContract()`) provides bindings to every stage and requires outputs
	 *   of the export stage only; its ids, classes and type names are part of the variant key, its locations are not.
	 *   Without one the stage provides every bind input itself and requires nothing, so only a missing bind class and
	 *   unknown target symbols fail.
	 */
	[[nodiscard]] Result<smr<const lang::ir::Resolved>, lang::ir::Diagnostics> resolveStageIr(
		ref<const lang::Intermediate> stage_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		ref<const StageFlagBits> flags_,
		ref<lang::ir::VariantCache> cache_,
		const bool exportStage_,
		const ptr<const MaterialFunctionSet> material_
	);

	/**
	 * The content key `composePipelineIr` caches a pipeline under: each stage's variant key (the last one sliced to
	 * the effect's exports only if `exportLast_`), the follow mask and the tier. Hashes the stage inputs only; nothing
	 * is resolved, so it is cheap on a hit and fails only on an empty or inconsistent stage list.
	 */
	[[nodiscard]] Result<lang::ir::PipelineKey, lang::ir::Diagnostics> pipelineKeyOf(
		const std::span<const ptr<const lang::Intermediate>> stages_,
		const std::span<const StageFlagBits> flags_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		const bool exportLast_,
		std::span<const u8> follows_,
		const lang::ir::Tier tier_,
		const ptr<const MaterialFunctionSet> material_
	);

	/**
	 * Composes the IR stages of one pipeline, in stage order: resolves each (`resolveStageIr`; the last stage is the
	 * export stage only if `exportLast_`, i.e. it is also the effect's last stage), lays all of them out in one pass (ids shared by stages get one slot, spec constants are
	 * numbered once per pipeline) and lowers each with that layout. The layout and the lowered stages are cached by
	 * the stages' variant keys in `layouts_`, so a hit lays out and lowers nothing. Returns one derivat per stage,
	 * owning a copy of its lowered intermediate. `pipeline_`, when given, receives the resolved pipeline (for
	 * `artifactOf`). `follows_[i]` (empty: all true) says stage i directly follows stage i-1 in the effect;
	 * the stage-chain check skips a pair separated by a legacy text stage. `tier_` is the SPIR-V emission depth.
	 */
	[[nodiscard]] Result<Vector<smr<StageDerivat>>, lang::ir::Diagnostics> composePipelineIr(
		std::span<const ptr<const lang::Intermediate>> stages_,
		std::span<const StageFlagBits> flags_,
		ref<const EffectProfile> profile_,
		ref<const EffectSpecification> spec_,
		ref<lang::ir::VariantCache> cache_,
		ref<lang::ir::PipelineLayoutCache> layouts_,
		smr<const lang::ir::ResolvedPipeline>* pipeline_,
		const bool exportLast_,
		std::span<const u8> follows_,
		const lang::ir::Tier tier_,
		const ptr<const MaterialFunctionSet> material_
	);

	/**
	 * The artifact of a composed pipeline (`flags_[i]` is stage i of `pipeline_`): SPIR-V and interface per stage, the
	 * layout as the sorted union of the stages' slots (bind types by class), the merged push ranges, the pipeline's
	 * spec constants and the vertex input read from the lowered vertex stage. Fails (and runs `isValidArtifact` last) when a
	 * flag disagrees with its interface, a slot has no or conflicting classes, or a vertex input has no location or format.
	 */
	[[nodiscard]] Result<PipelineArtifact, lang::ir::Diagnostics> artifactOf(
		ref<const lang::ir::ResolvedPipeline> pipeline_,
		const std::span<const StageFlagBits> flags_
	);
}

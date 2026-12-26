#include "StageComposer.hpp"

#include "StageIr.hpp"
#include "../Profile/EffectProfile.hpp"
#include "../Spec/EffectSpecification.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Logging;

using namespace hg::engine::accel;
using namespace hg;

/**/

void StageComposer::setTokenizer(mref<non_owning_rptr<const Tokenizer>> tokenizer_) {
	_tokenizer = std::move(tokenizer_);
}

non_owning_rptr<const Tokenizer> StageComposer::getTokenizer() const noexcept {
	return _tokenizer;
}

Opt<PipelineArtifact> StageComposer::compose(
	cref<smr<const EffectProfile>> profile_,
	cref<smr<const EffectSpecification>> specifications_,
	cref<smr<AccelerationPipeline>> targetPass_,
	const lang::ir::Tier tier_,
	// The stages and the shader key do not take the material yet
	[[maybe_unused]] const ptr<const MaterialFunctionSet> material_
) const {

	const auto& stages = targetPass_->getEffect()->getStages();

	Vector<ptr<const lang::Intermediate>> irStages {};
	Vector<StageFlagBits> irFlags {};

	for (const auto& stage : stages) {

		const auto source = stage->getIntermediate();
		if (source == nullptr || source->ir == nullptr) {
			Logger::error(
				"Failed to compose effect '{}': stage {} has no ir intermediate (legacy text stages are not supported).",
				targetPass_->getEffect()->getName(),
				static_cast<u32>(stage->getFlagBits())
			);
			return None;
		}

		irStages.push_back(source.get());
		irFlags.push_back(stage->getFlagBits());
	}

	if (irStages.empty()) {
		return None;
	}

	/* one layout for all stages; the last of them is sliced to the effect's exports */
	auto pipeline = smr<const lang::ir::ResolvedPipeline> {};
	auto composed = composePipelineIr(
		irStages,
		irFlags,
		*profile_,
		*specifications_,
		_variants,
		_pipelineLayouts,
		&pipeline,
		true,
		{},
		tier_
	);

	if (not composed.has_value()) {
		auto sink = engine::diag::LogSink {};
		for (auto& diagnostic : composed.error()) {
			diagnostic.addNote("while composing effect '" + targetPass_->getEffect()->getName() + "'");
			sink.emit(std::move(diagnostic));
		}

		return None;
	}

	auto artifact = artifactOf(*pipeline, irFlags);

	if (not artifact.has_value()) {
		for (const auto& diagnostic : artifact.error()) {
			Logger::error("Failed to lay out ir stages: {}", diagnostic.message());
		}

		return None;
	}

	return std::move(*artifact);
}

Result<lang::ir::PipelineKey, lang::ir::Diagnostics> StageComposer::keyOf(
	ref<const smr<const EffectProfile>> profile_,
	ref<const smr<const EffectSpecification>> specifications_,
	ref<const smr<AccelerationPipeline>> targetPass_,
	const lang::ir::Tier tier_,
	// The stages and the shader key do not take the material yet
	[[maybe_unused]] const ptr<const MaterialFunctionSet> material_
) const {
	auto irStages = Vector<ptr<const lang::Intermediate>> {};
	auto irFlags = Vector<StageFlagBits> {};

	for (const auto& stage : targetPass_->getEffect()->getStages()) {
		irStages.push_back(stage->getIntermediate().get());
		irFlags.push_back(stage->getFlagBits());
	}

	return pipelineKeyOf(irStages, irFlags, *profile_, *specifications_, true, {}, tier_);
}

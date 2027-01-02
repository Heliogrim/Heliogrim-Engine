#include "EffectCompiler.hpp"

#include <Engine.Common/__macro.hpp>

#include "Stage/StageComposer.hpp"

import Engine.Accel.Pipeline;
import Engine.Asserts;
import Engine.Logging;
import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] bool usable(ref<const PipelineArtifact> artifact_);

	/** Whether the device cannot run the artifact; logs why. */
	[[nodiscard]] bool rejected(
		ref<const PassCompiler> compiler_,
		ref<const EffectCompileRequest> request_,
		ref<const PipelineArtifact> artifact_
	);
}

EffectCompiler::EffectCompiler() noexcept = default;

EffectCompiler::EffectCompiler(
	mref<uptr<PassBuilder>> passBuilder_,
	mref<uptr<PassCompiler>> passCompiler_,
	mref<uptr<StageComposer>> stageComposer_
) noexcept :
	_passBuilder(std::move(passBuilder_)),
	_passCompiler(std::move(passCompiler_)),
	_stageComposer(std::move(stageComposer_)) {}

EffectCompiler::~EffectCompiler() noexcept = default;

EffectCompileResult EffectCompiler::compile(
	mref<EffectCompileRequest> request_
) const {
	return compile(std::move(request_), nullptr, nullptr, nullptr);
}

EffectCompileResult EffectCompiler::compile(
	mref<EffectCompileRequest> request_,
	ptr<const PipelineArtifact> hit_,
	ptr<PipelineArtifact> capture_,
	ptr<CreationFeedback> feedback_
) const {

	/* Assure request data to be present */
	/* Discover all tokens and resource dependencies */

	::hg::assertrt(not request_.effect.empty());
	::hg::assertrt(not request_.profile.empty());

	if (not request_.spec->targetSymbols().empty()) {

		// TODO: Check whether we can generate a subpass using IR breakpoints to pass data with carrier functions
		Vector<StageOutput> exports {};
		request_.effect->enumerateExportSymbols(exports);

		for (const auto& requested : request_.spec->targetSymbols()) {
			assert(
				std::ranges::contains(exports, requested.get(), [](cref<StageOutput> stageOut_){
					return stageOut_.symbol.get();
				})
			);
		}
	}

	// Warning: Move into stage composer
	// Warning: Temporary Solution
	EffectCompileResultAlias aliasing {}; {
		Vector<nmpt<const lang::Symbol>> symbols {};
		request_.effect->enumerateImportSymbols(reinterpret_cast<ref<Vector<StageInput>>>(symbols));
		request_.effect->enumerateExportSymbols(reinterpret_cast<ref<Vector<StageOutput>>>(symbols));

		for (const auto& symbol : symbols) {
			aliasing.mapping.emplace_back(symbol->symbolId, symbol->symbolId);
		}
	}

	/* Determine target pass type and spec based on effect */

	const auto buildPass = [&] {
		return _passBuilder->build(smr<const AccelerationEffect> { request_.effect }, request_.spec, request_.profile);
	};

	/* A stored artifact builds directly (no compose); an unusable one falls through to the full compile. */

	if (hit_ != nullptr) {
		if (usable(*hit_)) {
			/* composing again would give the same needs */
			if (rejected(*_passCompiler, request_, *hit_)) {
				return { .flag = EffectCompileResultFlag::eFailed };
			}

			auto hitPass = buildPass();
			if (hitPass == nullptr) {
				return { .flag = EffectCompileResultFlag::eFailed };
			}

			if (auto pipeline = _passCompiler->compile(request_.spec, std::move(hitPass), *hit_, feedback_)) {
				return {
					.flag = EffectCompileResultFlag::eCompiled,
					.alias = std::move(aliasing),
					.pipeline = std::move(pipeline)
				};
			}
		}

		Logger::warn("Stored pipeline artifact could not be built; composing in full.");
	}

	auto pass = buildPass();
	if (pass == nullptr) {
		return { .flag = EffectCompileResultFlag::eFailed };
	}

	/* Compose a modified ordered list of stage */

	// TODO: Stage Composer should emit a set of Binding Layouts (vkDescriptorLayout)
	//  Binding layouts should be based on group and rate information, which should be present
	//  We might have to relate to exposed symbol properties, due to lack of information.

	// TODO: If there is a present set of targeted export symbols, we have to back-propagate those requirements. \
	//  Therefore, we are required to strip down all present stages of the provided effect, to just support the expected
	//  exports. If we have leftovers, we should trim them as well to prevent additional resource allocations or speculatively
	//  expose them. If no subset is provided, fast-forward the instructions and resources.

	// TODO: Check whether we want to generate the derivates before creating the target acceleration pass, cause we might \
	//  end up in a situation where we could strip down a complex shader-staging to a single compute instance.

	// Warning: We need to parse the shader code before the composing, cause composing is used to restructure and reduce the input.
	// Warning: Do we need to double parse the shader code? Using visual graph programming would give a an ir graph representation,
	// Warning:     which should be already enough; But textual shader input might not be transformable beforehand...

	// Accel Graph          -> IR \/
	// Accel Code -> Parser -> IR -> Compose Enrichment ( Profile Definitions, Specializations ) -> Composing ( Restructure, Reducing )
	//
	// Info: The created IR based on the graph or parse code might be incomplete, due to the profiles nature of providing definitions
	//          based on external dependencies.

	// After composing the actual stage derivates, we have to re-parse the generated code or consume the resulting IR and transform
	//  it into a IL which can be used by the spirv compiler.

	auto artifact = _stageComposer->compose(
		request_.profile,
		request_.spec,
		pass,
		request_.tier,
		request_.material.has_value() ? request_.material->set.get() : nullptr
	);

	// An empty artifact signals a failed compose (already logged by the composer).
	if (not artifact.has_value()) {
		return { .flag = EffectCompileResultFlag::eFailed };
	}

	if (rejected(*_passCompiler, request_, artifact.value())) {
		return { .flag = EffectCompileResultFlag::eFailed };
	}

	/* Finalize acceleration pipeline from the artifact */

	auto pipeline = _passCompiler->compile(request_.spec, std::move(pass), artifact.value(), feedback_);

	if (not pipeline) {
		return { .flag = EffectCompileResultFlag::eFailed };
	}

	if (capture_ != nullptr) {
		*capture_ = std::move(artifact).value();
	}

	return {
		.flag = EffectCompileResultFlag::eCompiled,
		.alias = std::move(aliasing),
		.pipeline = std::move(pipeline)
	};
}

/**/

namespace {
	bool rejected(
		ref<const PassCompiler> compiler_,
		ref<const EffectCompileRequest> request_,
		ref<const PipelineArtifact> artifact_
	) {
		const auto reason = compiler_.unsupported(artifact_);
		if (reason.has_value()) {
			Logger::error("Effect '{}' cannot run: {}", request_.effect->getName(), *reason);
		}

		return reason.has_value();
	}

	/** The directory is user-writable and drivers do not validate: check every stored stage at every tier (the cache never builds at eDev). */
	[[nodiscard]] bool usable(ref<const PipelineArtifact> artifact_) {
		if (not isValidArtifact(artifact_)) {
			return false;
		}

		for (const auto& stage : artifact_.stages) {
			if (not lang::ir::spirv::validate(std::span<const u32> { stage.data(), stage.size() }, "stored-artifact").empty()) {
				return false;
			}
		}

		return true;
	}
}

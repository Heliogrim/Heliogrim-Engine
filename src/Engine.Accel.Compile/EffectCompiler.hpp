#pragma once

#include "EffectCompileRequest.hpp"
#include "EffectCompileResult.hpp"
#include "Pass/PassBuilder.hpp"
#include "Pass/PassCompiler.hpp"
#include "Stage/StageComposer.hpp"

namespace hg::engine::accel {
	class EffectCompiler {
	public:
		using this_type = EffectCompiler;

	public:
		EffectCompiler() noexcept;

		EffectCompiler(
			mref<uptr<PassBuilder>> passBuilder_,
			mref<uptr<PassCompiler>> passCompiler_,
			mref<uptr<StageComposer>> stageComposer_
		) noexcept;

		~EffectCompiler() noexcept;

	private:
		uptr<PassBuilder> _passBuilder;
		uptr<PassCompiler> _passCompiler;

		uptr<StageComposer> _stageComposer;

	public:
		[[nodiscard]] EffectCompileResult compile(
			mref<EffectCompileRequest> request_
		) const;

		/** A full compile fills `capture_` with the composed artifact; a usable `hit_` builds without composing and leaves `capture_` untouched. */
		[[nodiscard]] EffectCompileResult compile(
			mref<EffectCompileRequest> request_,
			ptr<const PipelineArtifact> hit_,
			ptr<PipelineArtifact> capture_,
			ptr<CreationFeedback> feedback_ = nullptr
		) const;
	};
}

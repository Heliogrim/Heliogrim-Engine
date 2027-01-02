#pragma once

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	class macro_novtable PassCompiler {
	public:
		using this_type = PassCompiler;

	public:
		PassCompiler() noexcept = default;

		virtual ~PassCompiler() noexcept = default;

	protected:
		non_owning_rptr<const class Tokenizer> _tokenizer;

	public:
		[[nodiscard]] non_owning_rptr<const class Tokenizer> getTokenizer() const noexcept;

		void setTokenizer(mref<non_owning_rptr<const class Tokenizer>> tokenizer_);

	public:
		[[nodiscard]] _Success_(return != nullptr) virtual smr<const AccelerationPipeline> compile(
			cref<smr<const class EffectSpecification>> specifications_,
			mref<smr<AccelerationPipeline>> source_,
			ref<const PipelineArtifact> artifact_,
			ptr<CreationFeedback> feedback_
		) const = 0;

		/** Why the device cannot run the artifact, or none. */
		[[nodiscard]] virtual Opt<String> unsupported(ref<const PipelineArtifact> artifact_) const;
	};
}

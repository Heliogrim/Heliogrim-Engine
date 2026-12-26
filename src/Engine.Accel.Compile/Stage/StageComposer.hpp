#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	class StageComposer {
	public:
		using this_type = StageComposer;

	public:
		StageComposer() noexcept = default;

		~StageComposer() noexcept = default;

	private:
		non_owning_rptr<const class Tokenizer> _tokenizer;

		/* resolved ir stage variants, shared by every compose of this composer */
		mutable lang::ir::VariantCache _variants;

		/* laid out and lowered ir pipelines, keyed by their stages' variants */
		mutable lang::ir::PipelineLayoutCache _pipelineLayouts;

	public:
		void setTokenizer(mref<non_owning_rptr<const class Tokenizer>> tokenizer_);

		[[nodiscard]] non_owning_rptr<const class Tokenizer> getTokenizer() const noexcept;

	public:
		[[nodiscard]] Opt<PipelineArtifact> compose(
			cref<smr<const class EffectProfile>> profile_,
			cref<smr<const class EffectSpecification>> specifications_,
			cref<smr<AccelerationPipeline>> targetPass_,
			const lang::ir::Tier tier_,
			const ptr<const MaterialFunctionSet> material_
		) const;

		/**
		 * The key `compose` caches the effect's pipeline under; hashes the stages only, resolves nothing.
		 */
		[[nodiscard]] Result<lang::ir::PipelineKey, lang::ir::Diagnostics> keyOf(
			ref<const smr<const class EffectProfile>> profile_,
			ref<const smr<const class EffectSpecification>> specifications_,
			ref<const smr<AccelerationPipeline>> targetPass_,
			const lang::ir::Tier tier_,
			const ptr<const MaterialFunctionSet> material_
		) const;
	};
}

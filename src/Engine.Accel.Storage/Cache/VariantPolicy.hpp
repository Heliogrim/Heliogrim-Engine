#pragma once

#include "PipelineStateKey.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel {
	enum class Admit : u8 {
		eCompile,
		eAlias,
		eFallbackOnly
	};

	struct Admission {
		Admit admit = Admit::eCompile;
		/** The key whose pipeline is shared; read for `eAlias` only. */
		Opt<PipelineStateKey> alias = None;
	};

	struct VariantStats {
		u64 entries = 0uLL;
		u32 inflight = 0uL;
	};

	/** Decides once per new key whether the cache compiles it, shares another key's pipeline or never compiles it. */
	class VariantPolicy {
	public:
		virtual ~VariantPolicy() = default;

		[[nodiscard]] virtual Admission admit(ref<const PipelineStateKey> key_, ref<const VariantStats> stats_) = 0;
	};
}

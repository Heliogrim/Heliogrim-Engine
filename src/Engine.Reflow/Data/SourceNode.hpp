#pragma once

#include "PollRate.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	class BindingBase;
}

namespace hg::engine::reflow {
	template <class T_>
	class SourceNode {
	public:
		virtual ~SourceNode() = default;

	public:
		/** Writes the value; returns false and leaves into_ alone when there is none. */
		[[nodiscard]] virtual bool read(ref<T_> into_) = 0;

		/** The poll rate, fallback_ when none was given; None when only signals feed it. */
		[[nodiscard]] virtual Opt<PollRate> rate(const PollRate fallback_) const noexcept = 0;

		/** Registers the binding at every signal below. */
		virtual void subscribe(ref<const sptr<BindingBase>> binding_) = 0;
	};
}

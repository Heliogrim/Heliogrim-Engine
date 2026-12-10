#pragma once

#include "InputBinding.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	class InputBindingList {
	public:
		using this_type = InputBindingList;

	private:
		Vector<InputBinding> _bindings;

	public:
		bool addBinding(mref<InputBinding> binding_);

	public:
		[[nodiscard]] Opt<Result<Arci<Action>, engine::diag::Diagnostic>> invoke(ref<const InlineAutoArray<u32, 4>> keys_) const;

		/** Like invoke, with the label of the matched binding; the condition is evaluated once. */
		[[nodiscard]] Opt<std::pair<String, Result<Arci<Action>, engine::diag::Diagnostic>>> invokeLabelled(ref<const InlineAutoArray<u32, 4>> keys_) const;
	};
}

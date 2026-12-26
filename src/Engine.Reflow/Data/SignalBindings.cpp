#include "SignalBindings.hpp"

#include "BindingBase.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void pruneBindings(ref<Vector<wptr<BindingBase>>> bindings_);
}

/**/

void hg::engine::reflow::notifyBindings(ref<Vector<wptr<BindingBase>>> bindings_) {
	pruneBindings(bindings_);

	for (const auto& entry : bindings_) {
		if (const auto binding = entry.lock()) {
			binding->markDue();
		}
	}
}

void hg::engine::reflow::subscribeBinding(ref<Vector<wptr<BindingBase>>> bindings_, ref<const sptr<BindingBase>> binding_) {
	pruneBindings(bindings_);

	/* By owner, which needs no complete BindingBase. */
	const auto present = std::ranges::any_of(
		bindings_,
		[&binding_](ref<const wptr<BindingBase>> other_) { return not other_.owner_before(binding_) && not binding_.owner_before(other_); }
	);
	if (not present) {
		bindings_.push_back(binding_);
	}
}

/**/

namespace {
	void pruneBindings(ref<Vector<wptr<BindingBase>>> bindings_) {
		std::erase_if(bindings_, [](ref<const wptr<BindingBase>> binding_) { return binding_.expired(); });
	}
}

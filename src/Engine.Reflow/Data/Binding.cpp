#include "Signal.hpp"

void hg::engine::reflow::notifyBindings(ref<Vector<wptr<BindingBase>>> bindings_) {
	std::erase_if(bindings_, [](ref<const wptr<BindingBase>> binding_) { return binding_.expired(); });
}

void hg::engine::reflow::subscribeBinding(ref<Vector<wptr<BindingBase>>> bindings_, ref<const sptr<BindingBase>> binding_) {
	notifyBindings(bindings_);

	/* By owner, which needs no complete BindingBase. */
	const auto present = std::ranges::any_of(
		bindings_,
		[&binding_](ref<const wptr<BindingBase>> other_) { return not other_.owner_before(binding_) && not binding_.owner_before(other_); }
	);
	if (not present) {
		bindings_.push_back(binding_);
	}
}

#include "SettleEdits.hpp"

#include "../Children.hpp"
#include "../Window/Window.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg::engine::reflow;
using namespace hg;

void hg::engine::reflow::settleEdits(ref<const sptr<Widget>> root_) {

	// Collected first and kept alive, a commit listener may change the tree
	auto widgets = Vector<sptr<Widget>> { root_ };
	for (size_t idx = 0uz; idx < widgets.size(); ++idx) {
		const auto children = widgets[idx]->children();
		widgets.insert(widgets.end(), children->begin(), children->end());
	}

	for (const auto& widget : widgets) {
		widget->settleEdit();
	}
}

bool hg::engine::reflow::isFocusInside(ref<const Widget> subtree_) {

	const auto window = Cast<Window>(subtree_.root());
	if (window == nullptr) {
		return false;
	}

	for (auto widget = sptr<Widget> { window->getFocusTarget() }; widget != nullptr; widget = widget->parent()) {
		if (widget.get() == &subtree_) {
			return true;
		}
	}

	return false;
}

void hg::engine::reflow::moveFocusOut(ref<const sptr<Widget>> subtree_, ref<const sptr<Widget>> target_) {

	if (target_ != nullptr && isFocusInside(*subtree_)) {
		target_->focus();
	}
}

void hg::engine::reflow::moveFocusOut(ref<const sptr<Widget>> subtree_) {

	if (not isFocusInside(*subtree_)) {
		return;
	}

	/* The window at the root stands for no focus */
	auto target = subtree_->parent();
	while (target->parent() != nullptr && not target->isFocusable()) {
		target = target->parent();
	}
	target->focus();
}

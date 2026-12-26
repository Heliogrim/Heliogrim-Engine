#include "SettleEdits.hpp"

#include "../Children.hpp"

import Engine.Common;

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

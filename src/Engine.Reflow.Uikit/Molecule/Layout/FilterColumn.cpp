#include "FilterColumn.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void foldHidden(ref<const Children> children_);
}

FilterColumn::FilterColumn() = default;

FilterColumn::~FilterColumn() = default;

string FilterColumn::getTag() const noexcept {
	return std::format(R"(FilterColumn <{:#x}>)", reinterpret_cast<u64>(this));
}

void FilterColumn::setShown(ref<const sptr<Widget>> child_, const bool shown_) {
	if (child_->state().isVisible() == shown_) {
		return;
	}

	if (shown_) {
		child_->state().set(WidgetStateFlagBits::eVisible);

	} else {
		child_->state().unset(WidgetStateFlagBits::eVisible);
	}
	child_->markLayoutPending();
}

PrefetchSizing FilterColumn::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {
	foldHidden(_children);
	return VerticalLayout::prefetchSizing(axis_, state_);
}

void FilterColumn::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {
	foldHidden(_children);
	VerticalLayout::computeSizing(axis_, passState_);
}

void FilterColumn::applyLayout(ref<ReflowState> state_) {
	// The later passes restore the wanted size of a child, which would take a gap again
	foldHidden(_children);
	VerticalLayout::applyLayout(state_);
}

/**/

namespace {
	void foldHidden(ref<const Children> children_) {
		for (const auto& child : children_) {
			if (child->state().isVisible()) {
				continue;
			}

			// A growing child would take a gap although it has no size
			::hg::assertd(child->getGrowFactor().y == 0.F);

			auto& state = child->getLayoutState();
			state.prefetchSize = math::fvec2 { 0.F };
			state.prefetchMinSize = math::fvec2 { 0.F };
			state.computeSize = math::fvec2 { 0.F };
		}
	}
}

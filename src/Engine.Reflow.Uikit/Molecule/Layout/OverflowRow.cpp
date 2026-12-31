#include "OverflowRow.hpp"

#include <Engine.Reflow/Widget/SettleEdits.hpp>

#include "Stack.hpp"
#include "../../Atom/Paint.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void stopGrowing(ref<const sptr<Widget>> widget_);

	// Hidden ones end up without size, so neither a gap nor a render, hit, Tab or binding
	// True when the visibility changed
	[[nodiscard]] bool place(ref<const sptr<Widget>> widget_, const bool shown_);

	void fold(ref<const sptr<Widget>> widget_, const float width_);
}

/**/

OverflowRow::OverflowRow(sptr<Widget> more_, sptr<Widget> trailing_) :
	InheritMeta(),
	_more(::hg::move(more_)),
	_trailing(::hg::move(trailing_)) {
	::hg::assertrt(_more != nullptr);
	set<attr::BoxLayout::widthGrow>(1.F);
}

OverflowRow::~OverflowRow() = default;

void OverflowRow::setItems(ref<const Vector<sptr<Widget>>> items_) {

	// A dropped item may be shown again elsewhere
	for (const auto& child : _children) {
		child->state().set(WidgetStateFlagBits::eVisible);
	}
	clearChildren();

	const auto append = [this](ref<const sptr<Widget>> child_) {
		stopGrowing(child_);
		addChild(child_);
	};

	_itemCount = static_cast<u32>(items_.size());
	for (const auto& item : items_) {
		append(item);
	}

	append(_more);
	if (_trailing != nullptr) {
		append(_trailing);
	}
}

void OverflowRow::setCurrent(Opt<u32> index_) {
	if (_current.value_or(~0u) == index_.value_or(~0u)) {
		return;
	}

	_current = index_;
	markLayoutPending();
}

u32 OverflowRow::hiddenCount() const noexcept {
	return _hidden;
}

bool OverflowRow::shouldTick() const noexcept {
	return _focusCheck || HorizontalLayout::shouldTick();
}

void OverflowRow::tick() {

	HorizontalLayout::tick();
	_focusCheck = false;

	for (u32 i = 1u; i < _itemCount; ++i) {
		if (not _children[i]->state().isVisible()) {
			moveFocusOut(_children[i], _more);
		}
	}

	if (_itemCount == 0u) {
		moveFocusOut(_more);

	} else if (not _more->state().isVisible()) {
		moveFocusOut(_more, _children[0]);
	}
}

PrefetchSizing OverflowRow::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto min = algorithm::unitAbsMin(get<attr::BoxLayout::minWidth>(), get<attr::BoxLayout::minHeight>());
	const auto max = algorithm::unitAbsMax(get<attr::BoxLayout::maxWidth>(), get<attr::BoxLayout::maxHeight>());
	const auto padding = get<attr::BoxLayout::padding>();

	math::fvec2 minimum {};
	math::fvec2 wanted {};

	if (axis_ == ReflowAxis::eXAxis) {

		const auto gap = get<attr::FlexLayout::colGap>();
		minimum.x = padding.x + padding.z;

		// The first item may shrink to nothing
		auto fixed = 0u;
		for (const auto& widget : { _itemCount > 1u ? _more : sptr<Widget> {}, _trailing }) {
			if (widget != nullptr) {
				minimum.x += widget->getLayoutState().prefetchSize.x;
				++fixed;
			}
		}
		minimum.x += gap * static_cast<float>(std::max(fixed + std::min(_itemCount, 1u), 1u) - 1u);

		wanted.x = padding.x + padding.z;
		auto taking = 0u;
		for (const auto& child : _children) {
			const auto width = child->getLayoutState().prefetchSize.x;
			if (child != _more && width > 0.F) {
				wanted.x += width;
				++taking;
			}
		}
		wanted.x += gap * static_cast<float>(std::max(taking, 1u) - 1u);

	} else {

		// Not the inherited one, a text folded to width 0 is high
		for (const auto& child : _children) {
			if (child->state().isVisible()) {
				minimum.y = std::max(minimum.y, child->getLayoutState().prefetchMinSize.y);
				wanted.y = std::max(wanted.y, child->getLayoutState().prefetchSize.y);
			}
		}
		minimum.y += padding.y + padding.w;
		wanted.y += padding.y + padding.w;
	}

	return { math::compClamp(min, minimum, max), math::compClamp(min, wanted, max) };
}

void OverflowRow::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {

	if (axis_ != ReflowAxis::eXAxis) {
		HorizontalLayout::computeSizing(axis_, passState_);
		return;
	}

	const auto padding = get<attr::BoxLayout::padding>();
	const auto gap = get<attr::FlexLayout::colGap>();
	const auto room = passState_.computeSize.x - padding.x - padding.z;

	// Widths count with one gap each, so every comparison allows one gap more than the room
	const auto advance = [gap](ref<const sptr<Widget>> widget_) {
		const auto width = widget_ != nullptr ? widget_->getLayoutState().prefetchSize.x : 0.F;
		return width > 0.F ? width + gap : 0.F;
	};

	auto all = advance(_trailing);
	for (u32 i = 0u; i < _itemCount; ++i) {
		all += advance(_children[i]);
	}

	auto shown = _itemCount;
	auto used = all;

	if (_itemCount > 0u && all > room + gap) {

		const auto reserved = advance(_trailing) + (_itemCount > 1u ? advance(_more) : 0.F);
		used = reserved + advance(_children[0]);

		for (shown = 1u; shown < _itemCount; ++shown) {
			const auto next = advance(_children[shown]);
			if (used + next > room + gap) {
				break;
			}

			used += next;
		}

		// Only the first one can be too wide, narrowing it here needs no shrink factor
		if (shown == 1u && used > room + gap) {
			fold(_children[0], std::max(room - reserved, 0.F));
			used = reserved + advance(_children[0]);
		}
	}

	for (u32 i = 0u; i < _itemCount; ++i) {
		_focusCheck |= place(_children[i], i < shown);
	}
	_focusCheck |= place(_more, shown < _itemCount);

	// Not wider than the content, so that nothing is left to grow into or to shrink
	auto content = passState_;
	content.computeSize.x = std::min(passState_.computeSize.x, std::max(used - gap, 0.F) + padding.x + padding.z);
	HorizontalLayout::computeSizing(axis_, content);

	const auto hidden = _itemCount - shown;
	const auto currentHidden = _current.has_value() && *_current >= shown && *_current < _itemCount;

	if (hidden == _hidden && currentHidden == _currentHidden) {
		return;
	}

	_hidden = hidden;
	_currentHidden = currentHidden;
	if (onOverflow) {
		onOverflow(_hidden, _currentHidden);
	}
}

void OverflowRow::applyLayout(ref<ReflowState> state_) {

	// The later passes restore the wanted width of a child, which would take a gap again
	for (const auto& child : _children) {
		if (not child->state().isVisible()) {
			fold(child, 0.F);
		}
	}

	HorizontalLayout::applyLayout(state_);
}

SharedPtr<OverflowRow> hg::engine::reflow::uikit::makeOverflowRow(sptr<Widget> more_, sptr<Widget> trailing_) {
	auto row = make_sptr<OverflowRow>(::hg::move(more_), ::hg::move(trailing_));
	row->setItems({});
	return row;
}

/**/

namespace {
	void stopGrowing(ref<const sptr<Widget>> widget_) {
		// Widget has no setter for layout attributes, so the kinds of widget a row is made of
		const auto stop = [&widget_]<class Widget_>(std::type_identity<Widget_>) {
			if (const auto typed = Cast<Widget_>(widget_)) {
				typed->template set<attr::BoxLayout::widthGrow>(0.F);
			}
		};
		stop(std::type_identity<HorizontalLayout> {});
		stop(std::type_identity<uikit::Stack> {});
		stop(std::type_identity<uikit::Paint> {});
		::hg::assertd(widget_->getGrowFactor().x == 0.F);
	}

	bool place(ref<const sptr<Widget>> widget_, const bool shown_) {
		const auto changed = widget_->state().isVisible() != shown_;
		if (shown_) {
			widget_->state().set(WidgetStateFlagBits::eVisible);
			return changed;
		}

		widget_->state().unset(WidgetStateFlagBits::eVisible);
		fold(widget_, 0.F);
		return changed;
	}

	void fold(ref<const sptr<Widget>> widget_, const float width_) {
		auto& state = widget_->getLayoutState();
		state.prefetchSize.x = width_;
		state.prefetchMinSize.x = width_;
		state.computeSize.x = width_;
	}
}

#include "TextEditInternal.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Platform;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

void uikit::focusTextClick(ref<bool> downBeforeFocus_, ref<bool> keepSelection_, const bool pressed_) noexcept {
	// Pressed without a down yet: the focusing click is still to come
	keepSelection_ = pressed_ && not std::exchange(downBeforeFocus_, false);
}

EventReply uikit::pressTextClick(
	ref<bool> downBeforeFocus_,
	ref<bool> keepSelection_,
	const bool focused_,
	ref<TextEditModel> model_,
	ref<Text> text_,
	ref<const MouseEvent> event_,
	const StringView emptyText_
) {

	// The focusing click leaves the select-all of the focus
	if (not focused_) {
		downBeforeFocus_ = true;
		return EventResponse::eUnhandled;
	}

	if (std::exchange(keepSelection_, false) || event_._button != input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	// The hit test has to measure the model text, so an open composition is cancelled
	if (not model_.composition().empty()) {
		endTextComposition(model_);
		showTextEdit(model_, text_, true, emptyText_);
	}

	const auto origin = text_.getLayoutState().layoutOffset.x +
		text_.getLayoutAttributes().valueOf<attr::BoxLayout::padding>().x;
	model_.setCaret(
		text_.hitIndex(static_cast<f32>(event_._pointer.x) - origin),
		(event_._modifier & input::mod::shift) != 0u
	);

	showTextEdit(model_, text_, true, emptyText_);
	return EventResponse::eConsumed;
}

void uikit::releaseTextClick(ref<bool> downBeforeFocus_, ref<bool> keepSelection_) noexcept {
	// The focusing press is over, even if its down never got here (consumed in preview)
	downBeforeFocus_ = false;
	keepSelection_ = false;
}

void uikit::endTextComposition(ref<TextEditModel> model_) {
	// The platform has to drop it too, or it commits later at a new caret or widget
	model_.setComposition({});
	if (auto platform = engine::Platform::get(); platform != None) {
		platform.value().clearTextComposition();
	}
}

String uikit::takeCompositionOnEnter(ref<TextEditModel> model_, ref<const KeyboardEvent> event_) {
	if ((event_._key != input::key::enter && event_._key != input::key::kpEnter) || model_.composition().empty()) {
		return {};
	}

	auto composed = String { model_.composition() };
	endTextComposition(model_);
	return composed;
}

f64 uikit::scrubTarget(
	ref<ScrubAnchor> anchor_,
	const f32 dx_,
	const f64 step_,
	const u32 modifier_,
	const f64 low_,
	const f64 high_
) noexcept {

	// Negated, so a NaN step does not move either
	if (not (step_ > 0.)) {
		return anchor_.from;
	}

	const auto at = [&anchor_, step_](const f32 travel_) {
		const auto pixelsPerStep = anchor_.fine ? 100. : 10.;
		return anchor_.from + static_cast<f64>(travel_ - anchor_.fromDx) * step_ / pixelsPerStep;
	};

	const auto fine = (modifier_ & input::mod::shift) != 0u;
	if (fine != anchor_.fine) {
		anchor_.from = math::clamp(at(anchor_.lastDx), low_, high_);
		anchor_.fromDx = anchor_.lastDx;
		anchor_.fine = fine;
	}

	anchor_.lastDx = dx_;
	const auto target = at(dx_);
	if ((modifier_ & input::mod::ctrl) == 0u) { return target; }

	const auto coarse = step_ * 10.;
	const auto snapped = std::round(target / coarse) * coarse;
	// A target inside the limits must not warn only because the snap overshoots them
	return low_ <= target && target <= high_ ? math::clamp(snapped, low_, high_) : snapped;
}

void uikit::showMixedKey(ref<Text> value_, const bool mixed_, const StringView fieldKey_) {

	auto& classes = value_.getStaticClassList();
	const auto next = mixed_ ? UikitComponentNames::fieldMixedText : fieldKey_;
	if (classes.contains(next)) {
		return;
	}

	// The first class wins, so the key goes back in front of "[Text]"
	classes.drop(mixed_ ? fieldKey_ : UikitComponentNames::fieldMixedText);
	classes.drop("[Text]"sv);
	classes.add(next);
	classes.add("[Text]"sv);
	value_.cascadeContextChange(true);
}

void uikit::buildFieldContent(
	ref<InputBase> input_,
	ref<Stack> content_,
	mref<sptr<Text>> value_,
	mref<sptr<Text>> unit_,
	sptr<Widget> leading_,
	const bool axis_
) {

	content_.getLayoutAttributes().update<engine::reflow::attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);

	// Second: a theme without a style for the component still styles these as text.
	value_->getStaticClassList().add("[Text]"sv);
	value_->stateHost = input_.shared_from_this();
	value_->set<attr::BoxLayout::widthGrow>(1.F);
	value_->set<attr::BoxLayout::widthShrink>(1.F);
	value_->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	if (leading_ != nullptr) {
		// The row centres its children, so only a box of its own can hand the full height to the leading part
		auto slot = make_sptr<HorizontalLayout>();
		slot->set<attr::BoxLayout::heightGrow>(1.F);
		slot->set<attr::BoxLayout::widthShrink>(0.F);
		slot->addChild(hg::move(leading_));
		row->addChild(hg::move(slot));
	}

	row->addChild(makeSpacer(UikitComponentNames::fieldPad));
	row->addChild(hg::move(value_));

	if (unit_ != nullptr) {
		unit_->getStaticClassList().add("[Text]"sv);
		unit_->stateHost = input_.shared_from_this();

		if (not axis_ || not unit_->getText().empty()) {
			row->addChild(makeSpacer(UikitComponentNames::fieldGap));
		}
		row->addChild(hg::move(unit_));
	}

	row->addChild(makeSpacer(UikitComponentNames::fieldPad));

	content_.addChild(makeFieldSurface(input_));
	content_.addChild(hg::move(row));
}

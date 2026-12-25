#include "TextEditInternal.hpp"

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

f64 uikit::scrubTarget(const f64 start_, const f32 dx_, const f64 step_, const u32 modifier_) noexcept {

	// Negated, so a NaN step does not move either
	if (not (step_ > 0.)) {
		return start_;
	}

	const auto pixelsPerStep = (modifier_ & input::mod::shift) != 0u ? 100. : 10.;
	const auto target = start_ + static_cast<f64>(dx_) * step_ / pixelsPerStep;
	return (modifier_ & input::mod::ctrl) != 0u ? std::round(target / step_) * step_ : target;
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
	mref<sptr<Text>> unit_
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

	row->addChild(makeSpacer(UikitComponentNames::fieldPad));
	row->addChild(hg::move(value_));

	if (unit_ != nullptr) {
		unit_->getStaticClassList().add("[Text]"sv);
		unit_->stateHost = input_.shared_from_this();

		row->addChild(makeSpacer(UikitComponentNames::fieldGap));
		row->addChild(hg::move(unit_));
	}

	row->addChild(makeSpacer(UikitComponentNames::fieldPad));

	content_.addChild(makeFieldSurface(input_));
	content_.addChild(hg::move(row));
}

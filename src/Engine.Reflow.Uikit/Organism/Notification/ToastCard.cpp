#include "ToastCard.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// shortcut: toast metrics are constants until the theme provides notification sizes, move them there with the colours.
	constexpr float toastWidth = 280.F;
	constexpr float toastPadding = 8.F;
	constexpr float toastGap = 4.F;
	constexpr float iconSize = 16.F;

	[[nodiscard]] ReflowUnit absolute(const float value_);
	[[nodiscard]] StringView componentOf(const NoticeSeverity severity_);

	[[nodiscard]] StringView iconComponentOf(const NoticeSeverity severity_);
}

ToastCard::ToastCard() = default;

ToastCard::~ToastCard() = default;

u64 ToastCard::noticeId() const noexcept {
	return _noticeId;
}

bool ToastCard::hovered() const noexcept {
	return _hovered;
}

void ToastCard::adoptHover(const bool hovered_) {
	_hovered = hovered_;
}

EventReply ToastCard::invokeOnMouseEnter(ref<const MouseMoveEvent> event_) {
	_hovered = true;
	if (not _alive.expired()) {
		_center->setHovered(_noticeId, true);
	}
	return Stack::invokeOnMouseEnter(event_);
}

EventReply ToastCard::invokeOnMouseLeave(ref<const MouseMoveEvent> event_) {
	_hovered = false;
	if (not _alive.expired()) {
		_center->setHovered(_noticeId, false);
	}
	return Stack::invokeOnMouseLeave(event_);
}

EventReply ToastCard::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	return event_._button == ::hg::engine::input::mouse::left ? EventReply::consumed() : EventReply::unhandled();
}

EventReply ToastCard::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	if (event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	// The click may rebuild the column; copy the hook and touch nothing afterwards.
	if (const auto click = _primary) {
		click();
	}

	return EventReply::consumed();
}

sptr<ToastCard> ToastCard::make(ref<NotificationCenter> center_, ref<const Notice> notice_, std::function<void()> openHistory_) {
	auto card = make_sptr<ToastCard>();
	card->_center = &center_;
	card->_alive = center_.aliveToken();
	card->_noticeId = notice_.id;
	card->setName("toast-" + std::to_string(notice_.id));
	card->set<attr::BoxLayout::minWidth>(absolute(toastWidth));
	card->set<attr::BoxLayout::maxWidth>(absolute(toastWidth));

	card->_primary = notice_.actions.empty() || not notice_.actions.front().run ? std::move(openHistory_) : notice_.actions.front().run;

	auto background = make_sptr<Surface>();
	background->component = componentOf(notice_.severity);
	card->addChild(std::move(background));

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::padding>(Padding { toastPadding });
	row->set<attr::FlexLayout::colGap>(toastGap);
	card->addChild(row);

	auto icon = make_sptr<Surface>();
	icon->component = iconComponentOf(notice_.severity);
	icon->setName("toast-icon");
	icon->set<attr::BoxLayout::minWidth>(absolute(iconSize));
	icon->set<attr::BoxLayout::maxWidth>(absolute(iconSize));
	icon->set<attr::BoxLayout::minHeight>(absolute(iconSize));
	icon->set<attr::BoxLayout::maxHeight>(absolute(iconSize));
	row->addChild(std::move(icon));

	auto texts = make_sptr<VerticalLayout>();
	texts->set<attr::FlexLayout::rowGap>(toastGap);
	row->addChild(texts);

	auto title = make_sptr<Text>();
	title->setText(string { notice_.title });
	texts->addChild(std::move(title));

	auto description = make_sptr<Text>();
	description->setText(string { notice_.description });
	texts->addChild(std::move(description));

	if (not notice_.actions.empty()) {
		auto actions = make_sptr<HorizontalLayout>();
		actions->set<attr::FlexLayout::colGap>(toastGap);
		texts->addChild(actions);

		for (auto idx = 0uz; idx < notice_.actions.size() && idx < 2uz; ++idx) {
			auto button = make_sptr<ActionButton>();
			button->setName("toast-action-" + std::to_string(idx));
			button->addChild(makeStateSurface(UikitComponentNames::button));
			auto label = make_sptr<Text>();
			label->setText(string { notice_.actions[idx].label });
			button->addChild(std::move(label));
			button->onClick = notice_.actions[idx].run;
			actions->addChild(std::move(button));
		}
	}

	auto dismiss = make_sptr<ActionButton>();
	dismiss->setName("toast-dismiss-" + std::to_string(notice_.id));
	dismiss->addChild(makeStateSurface(UikitComponentNames::ghostButton));
	auto cross = make_sptr<Text>();
	cross->setText(string { "x" });
	dismiss->addChild(std::move(cross));
	dismiss->onClick = [center = &center_, alive = center_.aliveToken(), id = notice_.id]() {
		if (not alive.expired()) {
			center->dismiss(id);
		}
	};
	row->addChild(std::move(dismiss));

	return card;
}

/**/

namespace {
	[[nodiscard]] ReflowUnit absolute(const float value_) {
		return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ };
	}

	[[nodiscard]] StringView componentOf(const NoticeSeverity severity_) {
		switch (severity_) {
			case NoticeSeverity::eSuccess: return UikitComponentNames::toastSuccess;
			case NoticeSeverity::eWarning: return UikitComponentNames::toastWarning;
			case NoticeSeverity::eError: return UikitComponentNames::toastError;
			default: return UikitComponentNames::toastInfo;
		}
	}

	[[nodiscard]] StringView iconComponentOf(const NoticeSeverity severity_) {
		switch (severity_) {
			case NoticeSeverity::eSuccess: return UikitComponentNames::toastSuccessIcon;
			case NoticeSeverity::eWarning: return UikitComponentNames::toastWarningIcon;
			case NoticeSeverity::eError: return UikitComponentNames::toastErrorIcon;
			default: return UikitComponentNames::toastInfoIcon;
		}
	}
}

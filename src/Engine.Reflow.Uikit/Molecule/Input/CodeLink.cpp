#include "CodeLink.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Image.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] SharedPtr<uikit::Text> makePart(
		const StringView component_,
		ref<const String> content_,
		ref<const Widget> host_
	);

	void adopt(ref<const SharedPtr<Widget>> icon_, ref<const Widget> host_);
}

uikit::CodeLink::CodeLink() = default;

uikit::CodeLink::~CodeLink() {
	// A surface keeps a plain pointer to its host and the caller may keep the icon; image hosts expire by themselves
	for (const auto& icon : { _leading, _trailing }) {
		if (const auto surface = Cast<uikit::Surface>(icon); surface != nullptr && surface->stateHost == this) {
			surface->stateHost = nullptr;
		}
	}
}

string uikit::CodeLink::getTag() const noexcept {
	return std::format(R"(CodeLink <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::CodeLink::build(mref<CodeLinkOptions> options_) {
	_leading = ::hg::move(options_.leading);
	_trailing = ::hg::move(options_.trailing);
	onOpen = ::hg::move(options_.onOpen);

	getStaticClassList().add(UikitComponentNames::fieldHost);
	getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(makeSpacer(UikitComponentNames::fieldPad));

	if (_leading != nullptr) {
		adopt(_leading, *this);
		row->addChild(_leading);
		row->addChild(makeSpacer(UikitComponentNames::fieldGap));
	}

	auto file = makePart(UikitComponentNames::fieldText, options_.file, *this);
	file->set<attr::BoxLayout::widthShrink>(1.F);
	file->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, 0.F });
	row->addChild(::hg::move(file));

	if (options_.line != 0u) {
		auto line = makePart(UikitComponentNames::codeLinkLine, std::format(": {}", options_.line), *this);
		line->set<attr::BoxLayout::widthShrink>(0.F);
		row->addChild(makeSpacer(UikitComponentNames::fieldGap));
		row->addChild(::hg::move(line));
	}

	if (_trailing != nullptr) {
		adopt(_trailing, *this);
		auto fill = make_sptr<HorizontalLayout>();
		fill->set<attr::BoxLayout::widthGrow>(1.F);
		row->addChild(::hg::move(fill));
		row->addChild(makeSpacer(UikitComponentNames::fieldGap));
		row->addChild(_trailing);
	}

	row->addChild(makeSpacer(UikitComponentNames::fieldPad));
	addChild(makeStateSurface(UikitComponentNames::field));
	addChild(::hg::move(row));
}

void uikit::CodeLink::onStyleStatesChanged() {
	Button::onStyleStatesChanged();

	// Button only forwards to surfaces, texts and images; any other icon widget has to hear it too
	for (const auto& icon : { _leading, _trailing }) {
		if (icon != nullptr) {
			icon->onStyleStatesChanged();
		}
	}
}

EventReply uikit::CodeLink::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	if (not isEnabled()) {
		return EventReply::unhandled();
	}

	if (event_._key != ::hg::engine::input::key::enter && event_._key != ::hg::engine::input::key::space) {
		return Button::invokeOnKeyDown(event_);
	}

	// The call may destroy this link
	if (const auto open = onOpen) {
		open();
	}
	return EventReply::handled();
}

EventReply uikit::CodeLink::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	if (not isEnabled() || event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	Button::invokeOnMouseButtonDown(event_);
	return EventReply::consumed();
}

EventReply uikit::CodeLink::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	// Pressed only while the press started on this link or a child of it
	if (not isEnabled() || event_._button != ::hg::engine::input::mouse::left || not state().isPressed()) {
		return EventReply::unhandled();
	}

	Button::invokeOnMouseButtonUp(event_);
	if (const auto open = onOpen) {
		open();
	}
	return EventReply::consumed();
}

sptr<uikit::CodeLink> uikit::makeCodeLink(mref<CodeLinkOptions> options_) {
	auto link = make_sptr<CodeLink>();
	link->build(::hg::move(options_));
	return link;
}

/**/

namespace {
	SharedPtr<uikit::Text> makePart(const StringView component_, ref<const String> content_, ref<const Widget> host_) {
		auto part = make_sptr<uikit::Text>(ReflowClassList { component_ }, nullptr);
		// Second: a theme without a style for the component still styles these as text.
		part->getStaticClassList().add("[Text]"sv);
		part->stateHost = host_.weak_from_this();
		part->setText(content_);
		return part;
	}

	void adopt(ref<const SharedPtr<Widget>> icon_, ref<const Widget> host_) {
		if (const auto image = Cast<uikit::Image>(icon_)) {
			image->stateHost = host_.weak_from_this();

		} else if (const auto surface = Cast<uikit::Surface>(icon_)) {
			surface->stateHost = &host_;
		}
	}
}

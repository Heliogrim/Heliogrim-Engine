#include "Card.hpp"

#include "../Atom/Paint.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

/**/

uikit::Card::Card() = default;

uikit::Card::~Card() = default;

string uikit::Card::getTag() const noexcept {
	return std::format(R"(Card <{:#x}>)", reinterpret_cast<u64>(this));
}

Opt<ref<const theming::ThemeProvisioner>> uikit::Card::findParentProvisioner() const noexcept {
	return hasParent() ? parent()->cachedUpdateNearestProvisioner(false) : None;
}

Opt<ref<const theming::ThemeProvisioner>> uikit::Card::cachedUpdateNearestProvisioner(bool localInvalidate_) noexcept {

	const auto parentProvisioner = findParentProvisioner();
	setLocalContextParent(parentProvisioner.has_value() ? Some(parentProvisioner->getContext()) : None);

	return Some(*this);
}

/**/

SharedPtr<uikit::Card> uikit::makeCard(mref<CardCreateOptions> options_) {

	auto card = make_sptr<Card>();
	auto background = make_sptr<uikit::Paint>(ReflowClassList { "[Card] > background"sv }, nullptr);
	card->addChild(::hg::move(background));

	if (options_.children != nullptr) {
		card->addChild(::hg::move(options_.children));
	}

	return card;
}

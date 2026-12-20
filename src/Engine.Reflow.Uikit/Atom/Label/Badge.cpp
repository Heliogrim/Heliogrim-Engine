#include "Badge.hpp"

#include "../Text.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Stack> uikit::makeBadge(String label_, const Tone tone_) {

	const auto keys = badgeKeys(tone_);

	std::ranges::transform(label_, label_.begin(), [](const char c_) {
		return static_cast<char>(c_ >= 'a' && c_ <= 'z' ? c_ - 'a' + 'A' : c_);
	});

	auto badge = make_sptr<Stack>();
	badge->set<attr::BoxLayout::widthShrink>(0.F);
	badge->set<attr::BoxLayout::heightShrink>(0.F);
	badge->addChild(makeStateSurface(keys.surface));

	auto text = make_sptr<Text>(ReflowClassList { keys.text }, nullptr);
	text->setText(label_);
	text->stateHost = badge;
	text->set<attr::BoxLayout::widthShrink>(0.F);
	badge->addChild(::hg::move(text));

	return badge;
}

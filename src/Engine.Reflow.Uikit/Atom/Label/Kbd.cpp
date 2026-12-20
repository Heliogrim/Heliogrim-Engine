#include "Kbd.hpp"

#include "../Text.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Stack> uikit::makeKbd(String label_) {

	auto kbd = make_sptr<Stack>();
	kbd->set<attr::BoxLayout::widthShrink>(0.F);
	kbd->set<attr::BoxLayout::heightShrink>(0.F);
	kbd->addChild(makeStateSurface(UikitComponentNames::kbd));

	auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::kbdText }, nullptr);
	text->setText(::hg::move(label_));
	text->stateHost = kbd;
	text->set<attr::BoxLayout::widthShrink>(0.F);
	kbd->addChild(::hg::move(text));

	return kbd;
}

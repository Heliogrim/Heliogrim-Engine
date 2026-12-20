#include "Chip.hpp"

#include "../Text.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Stack> uikit::makeChip(String label_, const bool on_) {

	auto chip = make_sptr<Stack>();
	chip->set<attr::BoxLayout::widthShrink>(0.F);
	chip->set<attr::BoxLayout::heightShrink>(0.F);
	chip->setStyleState(InteractiveStateFlagBits::eSelected, on_);
	chip->addChild(makeStateSurface(UikitComponentNames::chip));

	auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::chipText }, nullptr);
	text->setText(::hg::move(label_));
	text->stateHost = chip;
	text->set<attr::BoxLayout::widthShrink>(0.F);
	chip->addChild(::hg::move(text));

	return chip;
}

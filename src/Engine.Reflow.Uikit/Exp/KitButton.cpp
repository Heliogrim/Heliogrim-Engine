#include "KitButton.hpp"

#include "../Atom/Text.hpp"
#include "../Atom/Layout/HorizontalLayout.hpp"
#include "../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::ActionButton> uikit::makeKitButton(mref<KitButtonOptions> options_) {

	const auto keys = buttonKeys(options_.variant, options_.size);

	auto button = make_sptr<ActionButton>();
	button->set<attr::BoxLayout::widthShrink>(0.F);
	button->set<attr::BoxLayout::heightShrink>(0.F);
	button->set<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
	button->onClick = ::hg::move(options_.onClick);
	button->addChild(makeStateSurface(keys.surface));

	auto label = make_sptr<Text>(ReflowClassList { keys.text }, nullptr);
	label->setText(options_.label);
	label->stateHost = button;
	label->set<attr::BoxLayout::widthShrink>(0.F);

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthShrink>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(makeSpacer(keys.pad));

	if (options_.icon != nullptr) {
		row->addChild(::hg::move(options_.icon));
		row->addChild(makeSpacer(UikitComponentNames::buttonIconGap));
	}

	row->addChild(::hg::move(label));
	row->addChild(makeSpacer(keys.pad));
	button->addChild(::hg::move(row));

	return button;
}

#include "Tooltip.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Label/Kbd.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Stack> uikit::makeTooltip(ref<const TooltipContent> content_) {

	auto tooltip = make_sptr<Stack>();
	tooltip->set<attr::BoxLayout::widthShrink>(0.F);
	tooltip->set<attr::BoxLayout::heightShrink>(0.F);
	tooltip->addChild(makeStateSurface(UikitComponentNames::tooltip));

	auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::tooltipText }, nullptr);
	text->setText(content_.text);
	text->stateHost = tooltip;
	text->set<attr::BoxLayout::widthShrink>(0.F);

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthShrink>(0.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(makeSpacer(UikitComponentNames::tooltipPadX));
	row->addChild(::hg::move(text));

	if (not content_.kbd.empty()) {
		row->addChild(makeSpacer(UikitComponentNames::tooltipKbdGap));
		row->addChild(makeKbd(content_.kbd));
	}

	row->addChild(makeSpacer(UikitComponentNames::tooltipPadX));

	auto column = make_sptr<VerticalLayout>();
	column->set<attr::FlexLayout::rowGap>(0.F);
	column->addChild(makeSpacer(UikitComponentNames::tooltipPadY));
	column->addChild(::hg::move(row));
	column->addChild(makeSpacer(UikitComponentNames::tooltipPadY));
	tooltip->addChild(::hg::move(column));

	return tooltip;
}

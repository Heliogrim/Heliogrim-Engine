#include "Notice.hpp"

#include "../Text.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"
#include "../Layout/HorizontalLayout.hpp"
#include "../Layout/VerticalLayout.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

SharedPtr<uikit::Stack> uikit::makeNotice(String text_, const Tone tone_, SharedPtr<Widget> icon_) {

	const auto keys = noticeKeys(tone_);

	auto notice = make_sptr<Stack>();
	notice->set<attr::BoxLayout::widthGrow>(1.F);
	notice->set<attr::BoxLayout::heightShrink>(0.F);
	notice->addChild(makeStateSurface(keys.surface));

	auto text = make_sptr<Text>(ReflowClassList { keys.text }, nullptr);
	text->setText(::hg::move(text_));
	text->stateHost = notice;
	text->set<attr::BoxLayout::widthGrow>(1.F);

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eStart);

	row->addChild(makeSpacer(UikitComponentNames::noticePadX));

	if (icon_ != nullptr) {
		row->addChild(::hg::move(icon_));
		row->addChild(makeSpacer(UikitComponentNames::noticeIconGap));
	}

	row->addChild(::hg::move(text));
	row->addChild(makeSpacer(UikitComponentNames::noticePadX));

	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->addChild(makeSpacer(UikitComponentNames::noticePadY));
	column->addChild(::hg::move(row));
	column->addChild(makeSpacer(UikitComponentNames::noticePadY));
	notice->addChild(::hg::move(column));

	return notice;
}

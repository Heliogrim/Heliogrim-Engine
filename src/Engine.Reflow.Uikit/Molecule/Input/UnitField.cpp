#include "UnitField.hpp"

#include "DropdownField.hpp"
#include "InputDropdown.hpp"
#include "InputFloat.hpp"
#include "UnitFieldFrame.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void joinFrame(ref<uikit::Stack> content_);
}

SharedPtr<uikit::Stack> uikit::makeUnitField(
	SharedPtr<InputFloat> number_,
	SharedPtr<InputDropdown> unit_
) {
	auto surface = makeSpacer(UikitComponentNames::field);
	auto line = makeSpacer(UikitComponentNames::unitFieldLine);
	auto fill = makeSpacer(UikitComponentNames::unitFieldFill);

	joinFrame(*number_->getContent());
	joinFrame(*unit_->getContent());

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightShrink>(0.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	auto numberColumn = make_sptr<VerticalLayout>();
	numberColumn->set<attr::BoxLayout::widthGrow>(1.F);
	numberColumn->set<attr::BoxLayout::widthShrink>(1.F);
	numberColumn->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	numberColumn->addChild(number_);

	// The theme sizes a Stack by its component name, a layout not
	auto fillHost = make_sptr<Stack>(ReflowClassList { UikitComponentNames::unitFieldFillHost });
	fillHost->addChild(fill);

	auto unitColumn = make_sptr<Stack>(ReflowClassList { UikitComponentNames::unitFieldUnit });
	unitColumn->addChild(::hg::move(fillHost));
	unitColumn->addChild(unit_);

	row->addChild(::hg::move(numberColumn));
	row->addChild(line);
	row->addChild(::hg::move(unitColumn));

	auto frame = make_sptr<UnitFieldFrame>(
		::hg::move(number_),
		::hg::move(unit_),
		surface,
		::hg::move(line),
		::hg::move(fill)
	);
	frame->set<attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);
	frame->addChild(::hg::move(surface));
	frame->addChild(::hg::move(row));
	return frame;
}

/**/

namespace {
	// The input keeps its content, which gives up its ring room and surface to the frame
	void joinFrame(ref<uikit::Stack> content_) {
		content_.getStaticClassList() = ReflowClassList { uikit::UikitComponentNames::unitFieldPart };
		Cast<uikit::Surface>(content_.children()->front())->component = String { uikit::UikitComponentNames::unitFieldWell };
	}
}

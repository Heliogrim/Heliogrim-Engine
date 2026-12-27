#include "UnitFieldFrame.hpp"

#include "InputDropdown.hpp"
#include "InputFloat.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::UnitFieldFrame::UnitFieldFrame(
	sptr<InputFloat> number_,
	sptr<InputDropdown> unit_,
	sptr<Surface> frame_,
	sptr<Surface> line_,
	sptr<Surface> fill_
) :
	InheritMeta(ReflowClassList { UikitComponentNames::fieldHost }),
	_number(::hg::move(number_)),
	_unit(::hg::move(unit_)),
	_frame(::hg::move(frame_)),
	_line(::hg::move(line_)),
	_fill(::hg::move(fill_)) {

	_number->setStateFollower(this);
	_unit->setStateFollower(this);
	// The list takes the unit part with the line, and keeps its distance to the field border
	_unit->setListAnchor([this]() {
		const auto& line = _line->getLayoutState();
		const auto& unit = _unit->getLayoutState();
		const auto& frame = getLayoutState();
		const auto width = unit.layoutOffset.x + unit.layoutSize.x - line.layoutOffset.x;
		return PopupAnchor {
			math::vec2 { line.layoutOffset.x, frame.layoutOffset.y },
			math::vec2 { width, frame.layoutSize.y },
			PopupSide::eBelow,
			PopupAlign::eStart
		};
	});
	onStyleStatesChanged();
}

uikit::UnitFieldFrame::~UnitFieldFrame() {
	// The inputs may outlive the frame
	_unit->setListAnchor({});
	_number->setStateFollower(nullptr);
	_unit->setStateFollower(nullptr);
}

string uikit::UnitFieldFrame::getTag() const noexcept {
	return std::format(R"(UnitFieldFrame <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::UnitFieldFrame::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	using enum InteractiveStateFlagBits;
	const auto number = _number->styleStates();
	const auto unit = _unit->styleStates();

	for (const auto bit : { eHover, eFocus, eWarning, eInvalid }) {
		// The line belongs to neither input, so the frame's own hover counts too
		const auto own = bit == eHover && static_cast<bool>(styleStates() & eHover);
		_frame->setStyleState(bit, own || static_cast<bool>((number | unit) & bit));
	}

	// One locked part only dims its own text
	const auto locked = static_cast<bool>(number & eDisable) && static_cast<bool>(unit & eDisable);
	_frame->setStyleState(eDisable, locked);
	_line->setStyleState(eDisable, locked);

	_fill->setStyleState(eFocus, static_cast<bool>(unit & eFocus));
}

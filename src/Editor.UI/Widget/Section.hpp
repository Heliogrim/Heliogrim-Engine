#pragma once

#include "Collapse.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	/** A Collapse with a section header, open at the start, which draws the space and hairline below itself. */
	[[nodiscard]] sptr<Collapse> makeSection(String title_, SharedPtr<engine::reflow::Widget> icon_ = nullptr);

	/** The "Advanced" fold of a section, closed at the start. */
	[[nodiscard]] sptr<Collapse> makeAdvancedFold(const u32 count_, String hint_);
}

#pragma once

#include "PropertyContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui::service {
	/* The list of the rows of a section. */
	[[nodiscard]] sptr<engine::reflow::uikit::VerticalLayout> makeRows();

	/* A field row whose context menu resets the changed axes. */
	[[nodiscard]] sptr<engine::reflow::Widget> makeVectorRow(
		ref<const PropertyContext> context_,
		StringView label_,
		sptr<engine::reflow::uikit::InputVec> input_
	);

	/* The reason of a row as its tooltip, nothing without a tooltip service. */
	void explain(ref<const PropertyContext> context_, ref<const sptr<engine::reflow::Widget>> row_, String reason_);
}

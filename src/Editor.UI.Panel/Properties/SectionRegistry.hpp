#pragma once

#include "FoldStates.hpp"
#include "LiveSection.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::ui {
	/* The live sections of the panel, and the folds the user has chosen. */
	class SectionRegistry {
	private:
		Vector<LiveSection> _sections;
		FoldStates _folds;

	public:
		void add(LiveSection section_);

		/* Of the live sections, both folds, which are remembered as if the user had toggled them. */
		void setAllCollapsed(const bool collapsed_);

	public:
		[[nodiscard]] ref<FoldStates> folds() noexcept;
	};
}

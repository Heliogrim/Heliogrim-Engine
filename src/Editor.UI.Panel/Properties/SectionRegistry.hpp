#pragma once

#include "FoldStates.hpp"
#include "LiveSection.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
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

		/* Of the live sections of the asked subject, shown or not; returns the number of fields written. */
		/* An actor includes its components. Settle open edits first, else a later commit writes over the default. */
		u32 resetAll(ref<const engine::acs::ComponentKey> asked_);

		/* The live ones only. The visit must not add a section. */
		void forEach(FnRef<void(ref<LiveSection>)> visit_);

	public:
		[[nodiscard]] bool hasTransform() const;

		[[nodiscard]] ref<FoldStates> folds() noexcept;
	};
}

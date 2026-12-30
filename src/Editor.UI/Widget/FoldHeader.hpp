#pragma once

#include "FoldHeaderOptions.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * The clickable head of a Collapse: chevron, optional icon, title and trailing text.
	 */
	class FoldHeader :
		public InheritMeta<FoldHeader, engine::reflow::uikit::ActionButton> {
	public:
		using this_type = FoldHeader;

	public:
		FoldHeader();

		~FoldHeader() override;

	private:
		sptr<engine::reflow::uikit::Text> _chevron;
		sptr<engine::reflow::uikit::Text> _title;
		sptr<engine::reflow::uikit::Text> _trailing;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		/** Builds the children; call once, on an owned header. */
		void build(mref<FoldHeaderOptions> options_);

		/** Only shows the state; the Collapse owns it. */
		void setCollapsed(const bool collapsed_);

		[[nodiscard]] sptr<engine::reflow::uikit::Text> titleText() const noexcept;

		void setTrailing(const StringView text_);
	};
}

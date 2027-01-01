#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * A chip which can be clicked; "on" is the style state eSelected.
	 */
	class ClickChip :
		public InheritMeta<ClickChip, engine::reflow::uikit::ActionButton> {
	public:
		using this_type = ClickChip;

	public:
		ClickChip();

		~ClickChip() override;

	private:
		sptr<engine::reflow::uikit::Text> _label;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		/** Builds the children; call once, on an owned chip. With fill_ the text takes the whole width, centred. */
		void build(String label_, const StringView icon_, const bool fill_ = false);

		void setLabel(String label_);

		void setOn(const bool on_);

		[[nodiscard]] String label() const;
	};

	[[nodiscard]] sptr<ClickChip> makeClickChip(
		String label_,
		std::function<void()> onClick_,
		const StringView icon_ = {}
	);

	/** The "+N" chip of an overflow row: of fixed width, its text centred. The caller sets the text. */
	[[nodiscard]] sptr<ClickChip> makeMoreChip(std::function<void()> onClick_);
}

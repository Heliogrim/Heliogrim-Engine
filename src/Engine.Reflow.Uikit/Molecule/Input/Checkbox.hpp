#pragma once

#include "CheckboxStyle.hpp"
#include "CheckState.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class Surface;
	class Text;

	/**
	 * Labelled box with a lamp or tick glyph; click on the box or label and Space toggle it, mixed goes to on.
	 */
	class Checkbox :
		public InheritMeta<Checkbox, HorizontalLayout> {
	private:
		friend SharedPtr<Checkbox> makeCheckbox(CheckboxStyle, String, CheckState);

	public:
		using this_type = Checkbox;

	public:
		explicit Checkbox(const CheckboxStyle style_, const CheckState state_);

		~Checkbox() override;

	public:
		std::function<void(CheckState)> onChange;

	private:
		CheckboxStyle _style;
		CheckState _checked;
		SharedPtr<Surface> _box;
		SharedPtr<Surface> _glyph;
		SharedPtr<Text> _label;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		void setState(const CheckState state_);

		[[nodiscard]] CheckState state() const noexcept;

		void setEnabled(const bool enabled_);

	public:
		void onStyleStatesChanged() override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		void build(String label_, wptr<const Widget> self_);

		void refresh();

		void toggle();
	};

	[[nodiscard]] extern SharedPtr<Checkbox> makeCheckbox(
		const CheckboxStyle style_,
		String label_ = {},
		const CheckState state_ = CheckState::eOff
	);
}

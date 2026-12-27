#pragma once

#include "../../Atom/Layout/HorizontalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class ActionButton;
	class Text;

	/**
	 * Label of an input field: a dot while the input differs from its default, and a reset button while the hover host is hovered.
	 * The caller sets the label's width.
	 */
	class FieldLabel :
		public InheritMeta<FieldLabel, HorizontalLayout> {
	private:
		friend SharedPtr<FieldLabel> makeFieldLabel(
			const StringView,
			ref<const SharedPtr<InputBase>>,
			ref<const SharedPtr<Widget>>
		);

	public:
		using this_type = FieldLabel;

	public:
		FieldLabel(wptr<InputBase> input_, wptr<const Widget> hoverHost_);

		~FieldLabel() override;

	private:
		wptr<InputBase> _input;
		wptr<const Widget> _hoverHost;

		SharedPtr<HorizontalLayout> _dotSlot;
		SharedPtr<Text> _text;
		SharedPtr<ActionButton> _reset;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] sptr<Text> labelText() const noexcept;

		[[nodiscard]] sptr<ActionButton> resetButton() const noexcept;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	public:
		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

	private:
		void build(const StringView label_);

		void refresh();

		[[nodiscard]] bool wantsDot() const noexcept;

		[[nodiscard]] bool wantsReset() const noexcept;
	};

	[[nodiscard]] extern SharedPtr<FieldLabel> makeFieldLabel(
		const StringView label_,
		ref<const SharedPtr<InputBase>> input_,
		ref<const SharedPtr<Widget>> hoverHost_
	);
}

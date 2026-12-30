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
	 * Label of input fields: a dot while any input differs from its default, and a reset button while the hover host is
	 * hovered. A click on the label goes to the first input. The caller sets the label's width.
	 */
	class FieldLabel :
		public InheritMeta<FieldLabel, HorizontalLayout> {
	private:
		friend SharedPtr<FieldLabel> makeFieldLabel(
			const StringView,
			ref<const Vector<SharedPtr<InputBase>>>,
			ref<const SharedPtr<Widget>>
		);

	public:
		using this_type = FieldLabel;

	public:
		FieldLabel(Vector<wptr<InputBase>> inputs_, wptr<const Widget> hoverHost_);

		~FieldLabel() override;

	private:
		Vector<wptr<InputBase>> _inputs;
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
		ref<const Vector<SharedPtr<InputBase>>> inputs_,
		ref<const SharedPtr<Widget>> hoverHost_
	);
}

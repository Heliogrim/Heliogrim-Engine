#pragma once

#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class FieldLabel;
	class Text;

	/** A properties row: label column, control column, and below the control the message of the input. */
	class FieldRow :
		public InheritMeta<FieldRow, HorizontalLayout> {
	private:
		friend SharedPtr<FieldRow> makeFieldRow(
			const StringView,
			ref<const SharedPtr<InputBase>>,
			SharedPtr<Widget>
		);

	public:
		using this_type = FieldRow;

	public:
		explicit FieldRow(wptr<InputBase> input_);

		~FieldRow() override;

	private:
		wptr<InputBase> _input;

		SharedPtr<FieldLabel> _label;
		SharedPtr<VerticalLayout> _controlColumn;
		SharedPtr<Text> _message;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		// Null without an input
		[[nodiscard]] sptr<FieldLabel> label() const noexcept;

		[[nodiscard]] sptr<VerticalLayout> controlColumn() const noexcept;

		[[nodiscard]] sptr<Text> messageText() const noexcept;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	private:
		void build(const StringView label_, ref<const SharedPtr<InputBase>> input_, mref<SharedPtr<Widget>> control_);

		void refresh();

		[[nodiscard]] StringView wantedMessage() const noexcept;

		[[nodiscard]] bool showsMessage() const noexcept;
	};

	// A null control_ makes the input the control; without an input the row has no dot, reset or message
	[[nodiscard]] extern SharedPtr<FieldRow> makeFieldRow(
		const StringView label_,
		ref<const SharedPtr<InputBase>> input_,
		SharedPtr<Widget> control_ = nullptr
	);
}

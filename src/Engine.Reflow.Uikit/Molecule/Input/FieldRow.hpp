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

	/** A properties row: label column, control column, and below the control the first message of its inputs. */
	class FieldRow :
		public InheritMeta<FieldRow, HorizontalLayout> {
	private:
		friend SharedPtr<FieldRow> makeFieldRow(
			const StringView,
			Vector<SharedPtr<InputBase>>,
			SharedPtr<Widget>
		);

	public:
		using this_type = FieldRow;

	public:
		explicit FieldRow(Vector<wptr<InputBase>> inputs_);

		~FieldRow() override;

	private:
		Vector<wptr<InputBase>> _inputs;

		SharedPtr<FieldLabel> _label;
		// The label's own text with inputs
		SharedPtr<Text> _name;
		SharedPtr<VerticalLayout> _controlColumn;
		SharedPtr<VerticalLayout> _lines;
		SharedPtr<HorizontalLayout> _messageLine;
		SharedPtr<Text> _message;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		// Null without inputs
		[[nodiscard]] sptr<FieldLabel> label() const noexcept;

		[[nodiscard]] sptr<VerticalLayout> controlColumn() const noexcept;

		[[nodiscard]] sptr<Text> messageText() const noexcept;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	public:
		/** Marks name and values; true when one of them has part_. */
		bool highlight(const StringView part_);

		/** The focus is inside, or an input is in use. */
		[[nodiscard]] bool isInUse() const;

	private:
		void build(
			const StringView label_,
			ref<const Vector<SharedPtr<InputBase>>> inputs_,
			mref<SharedPtr<Widget>> control_
		);

		void refresh();

		[[nodiscard]] StringView wantedMessage() const noexcept;

		[[nodiscard]] bool showsMessage() const noexcept;
	};

	// A null control_ makes the first input the control; without inputs the row has no dot, reset or message
	[[nodiscard]] extern SharedPtr<FieldRow> makeFieldRow(
		const StringView label_,
		Vector<SharedPtr<InputBase>> inputs_,
		SharedPtr<Widget> control_
	);

	[[nodiscard]] extern SharedPtr<FieldRow> makeFieldRow(
		const StringView label_,
		ref<const SharedPtr<InputBase>> input_,
		SharedPtr<Widget> control_ = nullptr
	);
}

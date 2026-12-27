#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The open list of a dropdown: one row per label, one of them highlighted.
	 */
	class DropdownList :
		public InheritMeta<DropdownList, Stack> {
	public:
		using this_type = DropdownList;

	public:
		DropdownList();

		~DropdownList() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	private:
		Vector<String> _labels;
		Vector<SharedPtr<Stack>> _rows;
		std::function<void(u32)> _onPick;

		Opt<u32> _highlighted;
		// The letters typed since the list opened
		String _prefix;

	public:
		void build(Vector<String> labels_, const Opt<u32> highlighted_, std::function<void(u32)> onPick_);

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnTextInput(ref<const TextInputEvent> event_) override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

	private:
		[[nodiscard]] Opt<u32> rowAt(const math::vec2 point_) const;

		void highlight(const Opt<u32> index_);

		void pick(const u32 index_);
	};
}

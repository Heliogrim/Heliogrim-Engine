#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Row of mutually exclusive labelled items; the group is the one tab stop, Left and Right move the selection by one.
	 */
	class SegmentGroup :
		public InheritMeta<SegmentGroup, Stack> {
	public:
		friend SharedPtr<SegmentGroup> makeSegmentGroup(Vector<String>, u32);

	public:
		using this_type = SegmentGroup;

	public:
		SegmentGroup();

		~SegmentGroup() override;

	public:
		std::function<void(u32)> onChange;

	private:
		Vector<SharedPtr<Stack>> _items;
		u32 _selected = 0u;
		Opt<u32> _hovered;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		/** Clamps to the last item; fires onChange only when the selection changes. */
		void select(const u32 index_);

		[[nodiscard]] u32 selected() const noexcept;

		void setEnabled(const bool enabled_);

	public:
		void onStyleStatesChanged() override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseLeave(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		[[nodiscard]] Opt<u32> itemAt(const math::vec2 point_) const;

		void refresh(const u32 index_);

		void setHovered(const Opt<u32> index_);

		void build(Vector<String> labels_, const u32 selected_);
	};

	[[nodiscard]] extern SharedPtr<SegmentGroup> makeSegmentGroup(Vector<String> labels_, const u32 selected_ = 0u);
}

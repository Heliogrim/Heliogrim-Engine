#pragma once

#include "../Layout/Stack.hpp"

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
		Vector<SharedPtr<Surface>> _marks;
		Vector<SharedPtr<Text>> _texts;
		Opt<u32> _selected;
		Opt<u32> _hovered;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		/** Silent; None and an index past the end select nothing. */
		void select(const Opt<u32> index_);

		[[nodiscard]] Opt<u32> selected() const noexcept;

		/** Silent; draws a line under each of these items, an index past the end is ignored. */
		void mark(ref<const Vector<u32>> indices_);

		/** Marks only the selected item and clears the others. */
		bool highlight(const StringView part_);

		void setEnabled(const bool enabled_);

	public:
		void onStyleStatesChanged() override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseLeave(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		[[nodiscard]] Opt<u32> itemAt(const math::vec2 point_) const;

		/** A click or a key; fires onChange. */
		void pick(const u32 index_);
		void refresh(const u32 index_);

		void setHovered(const Opt<u32> index_);

		void build(Vector<String> labels_, const u32 selected_);
	};

	[[nodiscard]] extern SharedPtr<SegmentGroup> makeSegmentGroup(Vector<String> labels_, const u32 selected_ = 0u);
}

#pragma once

#include "InputChoice.hpp"
#include "SegmentGroup.hpp"

namespace hg::engine::reflow::uikit {
	/**
	 * Bindable SegmentGroup; the value is the index of the item, past the end no item is shown.
	 */
	class InputSegment :
		public InheritMeta<InputSegment, InputChoice<u32, SegmentGroup>> {
	public:
		using this_type = InputSegment;

	public:
		explicit InputSegment(SharedPtr<SegmentGroup> visual_);

		~InputSegment() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		Vector<u32> _mixedValues;

	public:
		/**
		 * Turns mixed on, a line per value of the selection. The owner calls this on each selection change
		 * (empty set: values unknown), or setMixed(false); setMixed(true) and a new bound value keep the lines.
		 */
		void setMixedValues(Vector<u32> values_);

		bool highlightValue(const StringView part_) override;

	protected:
		void present() override;
	};

	[[nodiscard]] extern SharedPtr<InputSegment> makeInputSegment(Vector<String> labels_);
}

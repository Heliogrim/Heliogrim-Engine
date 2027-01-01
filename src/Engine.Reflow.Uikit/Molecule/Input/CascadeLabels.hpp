#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class SliderTrack;
	class Text;

	/**
	 * The metres of near, the borders and far, each centred below its place on the track. A border label which would
	 * overlap the one before it, or the one of far, is hidden.
	 */
	class CascadeLabels :
		public InheritMeta<CascadeLabels, Stack> {
	public:
		using this_type = CascadeLabels;

	public:
		explicit CascadeLabels(mref<SharedPtr<engine::reflow::uikit::SliderTrack>> track_);

		~CascadeLabels() override;

	private:
		SharedPtr<engine::reflow::uikit::SliderTrack> _track;
		Vector<SharedPtr<Text>> _labels;
		::hg::u32 _used;
		// The track positions of the last layout
		std::array<::hg::f64, 3> _positions;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] SharedPtr<Text> label(const ::hg::u32 index_) const;

		// Once, after the row is shared
		void build();

		/** Near, the borders and far. */
		void show(const std::span<const ::hg::f32> metres_);

	public:
		void applyLayout(ref<ReflowState> state_) override;
	};
}

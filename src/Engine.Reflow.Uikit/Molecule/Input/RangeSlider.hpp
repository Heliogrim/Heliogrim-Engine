#pragma once

#include "SliderInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {

	struct RangeSliderDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::limits,
				engine::reflow::DataAttribute<math::vec2_t<::hg::f64>>
			>,
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::precision,
				engine::reflow::DataAttribute<InputFloatPrecision>
			>,
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::step,
				engine::reflow::DataAttribute<::hg::f64>
			>,
			engine::reflow::NamedAttribute<
				engine::reflow::attr::InputData::value,
				engine::reflow::DataAttribute<math::dvec2>
			>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	/**
	 * A value { low, high } on a track with two handles, which may touch and never cross. A value from outside with
	 * low > high is shown with both handles at low, and the first change orders it.
	 */
	class RangeSlider :
		public InheritMeta<RangeSlider, SliderInput<math::dvec2, RangeSliderDataAttributes>> {
	private:
		friend SharedPtr<RangeSlider> makeRangeSlider(const SliderScale);

	public:
		using this_type = RangeSlider;

	public:
		RangeSlider(mref<SharedPtr<engine::reflow::uikit::SliderTrack>> track_, const SliderScale scale_);

		~RangeSlider() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		std::array<bool, 2> _mixedEnds;

	public:
		/** Of one end, 0 is the low one. */
		void setMixed(const u32 handle_, const bool mixed_);

		[[nodiscard]] bool isEndMixed(const u32 handle_) const noexcept { return _mixedEnds[handle_]; }

		/** value() minus the value at the start of the gesture, for a multi-select commit. */
		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

		void reset() override;

	private:
		[[nodiscard]] ::hg::f64 stepped(const u32 handle_, const ::hg::f64 steps_) const noexcept;

		void moved(const u32 handle_, const ::hg::f64 position_, const engine::reflow::InputChangePhase phase_);

		// One gesture with a single eCommit
		void commitKey(const u32 handle_, const ::hg::f64 next_);

		using SliderInput::constrained;

		// As above, and not across the other end of base_
		[[nodiscard]] ::hg::f64 constrained(
			const ::hg::f64 requested_,
			const u32 handle_,
			ref<const value_type> base_
		) const noexcept;

		void write(const value_type next_) override;

		void showValue() override;

		// Bounds and fill after the positions of the handles
		void showRange();
	};

	[[nodiscard]] extern SharedPtr<RangeSlider> makeRangeSlider(const SliderScale scale_ = SliderScale::eLinear);
}

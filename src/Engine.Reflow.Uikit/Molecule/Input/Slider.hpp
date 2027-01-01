#pragma once

#include "SliderInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * One value on a `SliderTrack`, drawn over `span()`. A step of zero or less is a hundredth of the span, on eLog of
	 * the track. A value outside the span stays until the user moves towards it.
	 */
	class Slider :
		public InheritMeta<Slider, SliderInput<f64, InputFloatDataAttributes>> {
	private:
		friend SharedPtr<Slider> makeSlider(const SliderScale scale_);

	public:
		using this_type = Slider;

	public:
		Slider(mref<SharedPtr<SliderTrack>> track_, const SliderScale scale_);

		~Slider() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		/** The first step of a drag or a key clears it, gestureDelta() tells the difference. */
		void setMixed(const bool mixed_);

		/** value() minus the start of a drag which has sent a step, also between two moves, or of a key; else 0. */
		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

	public:
		void reset() override;

	private:
		[[nodiscard]] value_type stepped(const f64 steps_) const noexcept;

		void moved(const f64 position_, const engine::reflow::InputChangePhase phase_);

		// A key commits on its own, and one that changes nothing sends nothing
		void commitKey(const value_type next_);

		void write(const value_type next_) override;

		void showValue() override;
	};

	/**/

	[[nodiscard]] extern SharedPtr<Slider> makeSlider(const SliderScale scale_ = SliderScale::eLinear);
}

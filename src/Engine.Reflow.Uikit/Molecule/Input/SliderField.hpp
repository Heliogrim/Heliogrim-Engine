#pragma once

#include "Slider.hpp"
#include "SliderFieldInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct SliderFieldDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<f64>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	/**
	 * A `Slider` and an `InputFloat` behaving as one input. Limits of both are 0 to 1 until set; an endless limit needs
	 * a span, and a log scale a span or a lower limit above zero, before the first value or tick.
	 */
	class SliderField :
		public InheritMeta<
			SliderField,
			SliderFieldInput<f64, SliderFieldDataAttributes, engine::reflow::uikit::Slider, 1u>
		> {
	private:
		friend SharedPtr<SliderField> makeSliderField(const StringView, const SliderScale);

	public:
		using this_type = SliderField;
		using value_type = f64;

	public:
		SliderField(
			mref<SharedPtr<Widget>> content_,
			mref<SharedPtr<engine::reflow::uikit::Slider>> slider_,
			mref<SharedPtr<engine::reflow::uikit::InputFloat>> number_
		);

		~SliderField() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void tick() override;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::InputFloat> number() const noexcept;

		void setValue(const value_type next_);

		void setDefaultValue(Opt<value_type> default_) override;

		void setMixed(const bool mixed_);

		void setLimits(const f64 low_, const f64 high_);

		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

	public:
		void reset() override;

	private:
		void onSliderInput(const engine::reflow::InputChangePhase phase_);

		void onNumberInput(const engine::reflow::InputChangePhase phase_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<SliderField> makeSliderField(
		const StringView unit_ = {},
		const SliderScale scale_ = SliderScale::eLinear
	);
}

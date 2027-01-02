#pragma once

#include "RangeSlider.hpp"
#include "SliderFieldInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct RangeFieldDataAttributes final :
		public engine::reflow::DataAttributes<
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
	 * A `RangeSlider` and two `InputFloat`, low and high, behaving as one input. Each number is limited by the limits
	 * of the field and the other end, also while a value from outside has low above high. What `SliderField` says
	 * about limits and spans holds here.
	 */
	class RangeField :
		public InheritMeta<
			RangeField,
			SliderFieldInput<math::dvec2, RangeFieldDataAttributes, engine::reflow::uikit::RangeSlider, 2u>
		> {
	private:
		friend SharedPtr<RangeField> makeRangeField(const StringView, const SliderScale);

	public:
		using this_type = RangeField;
		using value_type = math::dvec2;

	public:
		RangeField(
			mref<SharedPtr<Widget>> content_,
			mref<SharedPtr<engine::reflow::uikit::RangeSlider>> slider_,
			mref<numbers_type> numbers_
		);

		~RangeField() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void tick() override;

	public:
		/** 0 is the low one. */
		[[nodiscard]] SharedPtr<engine::reflow::uikit::InputFloat> number(const u32 end_) const noexcept;

		void setValue(const value_type next_);

		void setDefaultValue(Opt<value_type> default_) override;

		void setMixed(const u32 end_, const bool mixed_);

		void setLimits(const f64 low_, const f64 high_);

		void setPrecision(const InputFloatPrecision precision_);

		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

	public:
		void reset() override;

	private:
		void onSliderInput(const engine::reflow::InputChangePhase phase_);

		void onNumberInput(const u32 end_, const engine::reflow::InputChangePhase phase_);

		void updateNumberLimits();
	};

	/**/

	[[nodiscard]] extern SharedPtr<RangeField> makeRangeField(
		const StringView unit_ = {},
		const SliderScale scale_ = SliderScale::eLinear
	);
}

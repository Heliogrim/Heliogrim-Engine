#pragma once

#include "InputFloat.hpp"
#include "Slider.hpp"
#include "../../Atom/Atom.hpp"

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
		public InheritMeta<SliderField, engine::reflow::Input<f64>>,
		public engine::reflow::uikit::Atom<SliderFieldDataAttributes, void, void> {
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

	private:
		SharedPtr<engine::reflow::uikit::Slider> _slider;
		SharedPtr<engine::reflow::uikit::InputFloat> _number;

		// The events of the parts are ignored (reset)
		bool _silent = false;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::Slider> slider() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::InputFloat> number() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(const value_type next_);

		void setDefaultValue(Opt<value_type> default_) override;

		void setMixed(const bool mixed_);

		void setLimits(const f64 low_, const f64 high_);

		void setPrecision(const InputFloatPrecision precision_);

		// A step of zero goes to the slider only, the number keeps its own
		void setStep(const f64 step_);

		void setSpan(ref<const math::dvec2> span_);

		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isMixed() const noexcept override;

		[[nodiscard]] bool isChanged() const noexcept override;

		[[nodiscard]] bool isEditing() const noexcept override;

		bool highlightValue(const StringView part_) override;

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void enable() override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		void settleEdit() override;

		void onLabelClick() override;

	public:
		void reset() override;

		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

	private:
		void onSliderInput(const engine::reflow::InputChangePhase phase_);

		void onNumberInput(const engine::reflow::InputChangePhase phase_);

		void writeSlot(const value_type next_);

		void emit(const engine::reflow::InputChangePhase phase_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<SliderField> makeSliderField(
		const StringView unit_ = {},
		const SliderScale scale_ = SliderScale::eLinear
	);
}

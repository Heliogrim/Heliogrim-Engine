#pragma once

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "InputFloat.hpp"
#include "../../Atom/Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * What SliderField and RangeField share: a slider and its numbers behaving as one bindable input, and the ways a
	 * call on the field reaches the parts.
	 */
	template <class Value_, class Attributes_, class Slider_, u32 Numbers_>
	class SliderFieldInput :
		public engine::reflow::Input<Value_>,
		public engine::reflow::uikit::Atom<Attributes_, void, void> {
	public:
		using value_type = Value_;
		using numbers_type = std::array<SharedPtr<engine::reflow::uikit::InputFloat>, Numbers_>;

	protected:
		SliderFieldInput(
			SharedPtr<Widget> content_,
			SharedPtr<Slider_> slider_,
			numbers_type numbers_,
			Attributes_ initial_
		) :
			engine::reflow::Input<Value_>(::hg::move(content_), ReflowClassList {}, nullptr),
			engine::reflow::uikit::Atom<Attributes_, void, void> { { ::hg::move(initial_) }, {}, {} },
			_slider(::hg::move(slider_)),
			_numbers(::hg::move(numbers_)) {
			this->bindAttributeOwner(this);
		}

	public:
		~SliderFieldInput() override = default;

	protected:
		SharedPtr<Slider_> _slider;
		numbers_type _numbers;

		// The events of the parts are ignored (reset)
		bool _silent = false;

	public:
		[[nodiscard]] bool isFocusable() const noexcept override {
			return false;
		}

	public:
		[[nodiscard]] bool shouldTick() const noexcept override {
			return this->state().isLayoutOrRenderPending() || this->message() != numbersMessage();
		}

	public:
		[[nodiscard]] SharedPtr<Slider_> slider() const noexcept {
			return _slider;
		}

		[[nodiscard]] value_type value() const noexcept override {
			return this->getDataAttributes().template valueOf<engine::reflow::attr::InputData::value>();
		}

		void setPrecision(const InputFloatPrecision precision_) {
			::hg::discard = _slider->getDataAttributes()
				.template update<engine::reflow::attr::InputData::precision>(precision_);
			for (const auto& number : _numbers) {
				::hg::discard = number->getDataAttributes()
					.template update<engine::reflow::attr::InputData::precision>(precision_);
			}
		}

		// A step of zero goes to the slider only, the numbers keep their own
		void setStep(const ::hg::f64 step_) {
			::hg::discard = _slider->getDataAttributes().template update<engine::reflow::attr::InputData::step>(step_);
			if (step_ <= 0.) {
				return;
			}

			for (const auto& number : _numbers) {
				::hg::discard = number->getDataAttributes()
					.template update<engine::reflow::attr::InputData::step>(step_);
			}
		}

		void setSpan(ref<const math::dvec2> span_) {
			_slider->setSpan(span_);
		}

		[[nodiscard]] bool isMixed() const noexcept override {
			return std::ranges::any_of(_numbers, [](const auto& number_) { return number_->isMixed(); });
		}

		[[nodiscard]] bool isEditing() const noexcept override {
			return _slider->isEditing() ||
				std::ranges::any_of(_numbers, [](const auto& number_) { return number_->isEditing(); });
		}

		bool highlightValue(const StringView part_) override {
			auto found = false;
			for (const auto& number : _numbers) {
				found = number->highlightValue(part_) || found;
			}
			return found;
		}

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override {
			// A listener of a cancelled gesture may drop the field
			const auto self = this->shared_from_this();
			engine::reflow::Input<Value_>::onBindingMissing(slot_, missing_);
			_slider->onBindingMissing(slot_, missing_);
			for (const auto& number : _numbers) {
				number->onBindingMissing(slot_, missing_);
			}
		}

		void enable() override {
			_slider->enable();
			for (const auto& number : _numbers) {
				number->enable();
			}
			engine::reflow::Input<Value_>::enable();
		}

		void disable() override {
			// A listener of a cancelled gesture may drop the field
			const auto self = this->shared_from_this();
			_slider->disable();
			for (const auto& number : _numbers) {
				number->disable();
			}
			engine::reflow::Input<Value_>::disable();
		}

		void setReadOnly(const bool readOnly_) override {
			const auto self = this->shared_from_this();
			_slider->setReadOnly(readOnly_);
			for (const auto& number : _numbers) {
				number->setReadOnly(readOnly_);
			}
			engine::reflow::Input<Value_>::setReadOnly(readOnly_);
		}

		void settleEdit() override {
			const auto self = this->shared_from_this();
			_slider->settleEdit();
			for (const auto& number : _numbers) {
				number->settleEdit();
			}
		}

		void onLabelClick() override {
			// As Tab: a read-only number takes the focus, a disabled or missing one does not
			if (_numbers.front()->isFocusable()) {
				_numbers.front()->focus();
			}
		}

	public:
		[[nodiscard]] engine::reflow::Widget::listen_handle_type onInputChange(
			engine::reflow::Widget::listen_fn_type<engine::reflow::InputChangeEvent> listenFn_
		) {
			return this->_emitter.on(engine::reflow::ReflowEventNames::InputChangeEvent, ::hg::move(listenFn_));
		}

	protected:
		// The field shows what the first rejecting number says
		void showMessage() {
			if (this->message() != numbersMessage()) {
				this->settleMessage(String { numbersMessage() });
			}
		}

		void writeSlot(const value_type next_) {
			::hg::discard = this->getDataAttributes().template update<engine::reflow::attr::InputData::value>(next_);
		}

		void emit(const engine::reflow::InputChangePhase phase_) {
			::hg::discard = this->_emitter.emit(
				engine::reflow::ReflowEventNames::InputChangeEvent,
				engine::reflow::InputChangeEvent { this->shared_from_this(), phase_ }
			);
		}

	private:
		[[nodiscard]] StringView numbersMessage() const noexcept {
			for (const auto& number : _numbers) {
				if (not number->message().empty()) {
					return number->message();
				}
			}
			return {};
		}
	};
}

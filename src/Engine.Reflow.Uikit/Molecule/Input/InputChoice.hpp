#pragma once

#include "../../Atom/Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	template <class Value_>
	using input_choice_attributes = engine::reflow::DataAttributes<
		engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<Value_>>
	>;

	template <class Value_>
	struct InputChoiceDataAttributes final :
		public input_choice_attributes<Value_> {
		using input_choice_attributes<Value_>::input_choice_attributes;
	};
}

namespace hg::engine::reflow::uikit {
	/**
	 * What InputSegment, InputCheckbox and InputSwitch share: the value of a bindable input around a visual, which
	 * keeps the drawing and the key handling and is the Tab stop.
	 */
	template <class Value_, class Visual_>
	class InputChoice :
		public engine::reflow::Input<Value_>,
		public engine::reflow::uikit::Atom<InputChoiceDataAttributes<Value_>, void, void> {
	public:
		using value_type = Value_;

	protected:
		explicit InputChoice(SharedPtr<Visual_> visual_) :
			engine::reflow::Input<Value_>(::hg::move(visual_), ReflowClassList {}, nullptr),
			engine::reflow::uikit::Atom<InputChoiceDataAttributes<Value_>, void, void>(
				{ InputChoiceDataAttributes<Value_> { Value_ {} } },
				{},
				{}
			) {
			this->bindAttributeOwner(this);
		}

	public:
		~InputChoice() override = default;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override {
			return this->isPristine() && this->state().isLayoutOrRenderPending();
		}

		void tick() override {
			if (this->isTouched() && this->isPristine()) {
				this->markAsUntouched();
			}

			present();
		}

	public:
		[[nodiscard]] SharedPtr<Visual_> getContent() const noexcept {
			return std::static_pointer_cast<Visual_>(this->_children.getChild());
		}

		[[nodiscard]] value_type value() const noexcept override {
			return this->getDataAttributes().template valueOf<attr::InputData::value>();
		}

		void setValue(const value_type value_) {
			if (this->getDataAttributes().template update<attr::InputData::value>(value_)) {
				present();
			}
		}

		void setMixed(const bool mixed_) {
			this->_mixed = mixed_;
			present();
		}

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override {
			engine::reflow::Input<Value_>::onBindingMissing(slot_, missing_);
			present();
		}

		void onStyleStatesChanged() override {
			engine::reflow::Input<Value_>::onStyleStatesChanged();

			// The bit, not isEditable(): disable() and enable() call this before they set the status
			const auto enabled = not static_cast<bool>(this->styleStates() & InteractiveStateFlagBits::eDisable);

			// Only on a change: setting it again drops the hover of the visual
			const auto visual = getContent();
			if (static_cast<bool>(visual->styleStates() & InteractiveStateFlagBits::eDisable) == enabled) {
				visual->setEnabled(enabled);
			}
		}

	public:
		void reset() override {
			if (this->_default == None || this->_missing) {
				return;
			}

			this->_mixed = false;
			setValue(this->_default.value());
			present();
			updateValueAndValidity();
		}

		void updateValueAndValidity(const bool propagate_ = false, const bool emit_ = true) override {
			this->markAsPristine();
			if (emit_) {
				::hg::discard = this->_emitter.emit(
					ReflowEventNames::InputChangeEvent,
					InputChangeEvent { this->shared_from_this() }
				);
			}
		}

		Widget::listen_handle_type onInputChange(Widget::listen_fn_type<InputChangeEvent> listenFn_) {
			return this->_emitter.on(ReflowEventNames::InputChangeEvent, ::hg::move(listenFn_));
		}

	protected:
		/** A click or a key of the user: one commit. */
		void pick(const value_type value_) {
			this->_mixed = false;
			setValue(value_);
			present();
			updateValueAndValidity();
		}

		// Pushes value, mixed and missing into the visual
		virtual void present() = 0;
	};
}

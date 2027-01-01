#pragma once

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "InputFloat.hpp"
#include "SliderMapping.hpp"
#include "SliderScale.hpp"
#include "SliderTrack.hpp"
#include "../../Atom/Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * What Slider and RangeSlider share: the value of a bindable input on a `SliderTrack`, its span, and the ways an
	 * open drag ends.
	 */
	template <class Value_, class Attributes_>
	class SliderInput :
		public engine::reflow::Input<Value_>,
		public engine::reflow::uikit::Atom<Attributes_, void, void> {
	public:
		using value_type = Value_;

	protected:
		SliderInput(SharedPtr<SliderTrack> track_, const SliderScale scale_, Attributes_ initial_) :
			engine::reflow::Input<Value_>(clone(track_), ReflowClassList {}, nullptr),
			engine::reflow::uikit::Atom<Attributes_, void, void> { { ::hg::move(initial_) }, {}, {} },
			_track(::hg::move(track_)),
			_scale(scale_),
			_span(),
			_gestureStart(),
			_gestureMixed(false) {
			this->bindAttributeOwner(this);
		}

	public:
		~SliderInput() override = default;

	protected:
		SharedPtr<SliderTrack> _track;
		SliderScale _scale;
		Opt<math::dvec2> _span;

		// Set from the first step of a gesture to its end
		Opt<value_type> _gestureStart;
		// A cancel brings it back
		bool _gestureMixed;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override {
			return this->state().isLayoutOrRenderPending();
		}

		void tick() override {
			// A bound value or new limits, also during a drag which has sent nothing
			if (_gestureStart == None) {
				showValue();
			}
		}

	public:
		void onStyleStatesChanged() override {
			engine::reflow::Input<Value_>::onStyleStatesChanged();

			// The track greys its handles and cancels its drag; last, that handler may drop the widget.
			// disable() ends the drag before, InputBase writes to the widget after this
			const auto disabled = static_cast<bool>(
				this->styleStates() & engine::reflow::InteractiveStateFlagBits::eDisable
			);
			_track->setStyleState(engine::reflow::InteractiveStateFlagBits::eDisable, disabled);
		}

	public:
		[[nodiscard]] SharedPtr<SliderTrack> track() const noexcept {
			return _track;
		}

		[[nodiscard]] value_type value() const noexcept override {
			return this->getDataAttributes().template valueOf<engine::reflow::attr::InputData::value>();
		}

		/** An unchanged value is a no-op, any other ends an open gesture with its eCancel first. */
		void setValue(const value_type next_) {

			if (next_ == value()) {
				return;
			}

			// The handler of the eCancel may drop the widget
			const auto self = this->shared_from_this();
			_track->cancelDrag();
			write(next_);
		}

		/** The drawn range inside the limits, unset the limits. A slider with an endless limit needs one. */
		void setSpan(ref<const math::dvec2> span_) {
			_span = span_;
			if (not isDragging()) {
				showValue();
			}
		}

		[[nodiscard]] math::dvec2 span() const noexcept {

			const auto& limits = this->getDataAttributes().template valueOf<engine::reflow::attr::InputData::limits>();
			return _span == None ? limits : spanWithin(_span.value(), limits);
		}

		[[nodiscard]] bool isDragging() const noexcept {
			return _track->isDragging();
		}

		[[nodiscard]] bool isEditing() const noexcept override {
			return isDragging();
		}

	public:
		void disable() override {

			// The handler of the eCancel may drop the widget
			const auto self = this->shared_from_this();
			_track->cancelDrag();
			engine::reflow::Input<Value_>::disable();
		}

		void setReadOnly(const bool readOnly_) override {

			// As in disable(), the base writes to the widget after the track has locked
			const auto self = this->shared_from_this();
			if (readOnly_) {
				_track->cancelDrag();
			}
			engine::reflow::Input<Value_>::setReadOnly(readOnly_);
		}

		void onBindingMissing(const StringView slot_, const bool missing_) override {

			// As in disable(), the base writes to the widget after the track has locked
			const auto self = this->shared_from_this();
			if (missing_ && slot_ == engine::reflow::attr::InputData::value) {
				_track->cancelDrag();
			}
			engine::reflow::Input<Value_>::onBindingMissing(slot_, missing_);
		}

		void settleEdit() override {
			_track->cancelDrag();
		}

	public:
		[[nodiscard]] engine::reflow::Widget::listen_handle_type onInputChange(
			engine::reflow::Widget::listen_fn_type<engine::reflow::InputChangeEvent> listenFn_
		) {
			return this->_emitter.on(engine::reflow::ReflowEventNames::InputChangeEvent, ::hg::move(listenFn_));
		}

	protected:
		[[nodiscard]] ::hg::f64 valueOf(const ::hg::f64 position_) const noexcept {
			return valueAt(position_, span(), _scale);
		}

		// Narrowed to the precision and then clamped to the limits, as InputFloat sends it
		[[nodiscard]] ::hg::f64 constrained(const ::hg::f64 requested_) const noexcept {

			const auto& limits = this->getDataAttributes().template valueOf<engine::reflow::attr::InputData::limits>();
			const auto precision = this->getDataAttributes()
				.template valueOf<engine::reflow::attr::InputData::precision>();
			return math::clamp(narrowed(requested_, precision), limits.x, limits.y);
		}

		void send(const value_type next_, const engine::reflow::InputChangePhase phase_) {
			write(next_);
			// Last, a listener reads the settled slider
			::hg::discard = this->_emitter.emit(
				engine::reflow::ReflowEventNames::InputChangeEvent,
				engine::reflow::InputChangeEvent { this->shared_from_this(), phase_ }
			);
		}

		// Before a move writes. False for the cancel of a gesture which never started; a cancel brings mixed_ back
		[[nodiscard]] bool openGesture(const engine::reflow::InputChangePhase phase_, const bool mixed_) {

			if (_gestureStart == None) {
				if (phase_ == engine::reflow::InputChangePhase::eCancel) {
					return false;
				}

				_gestureStart = value();
				_gestureMixed = mixed_;
			}
			return true;
		}

		// For reset(): null without a default to go to, else it holds the widget. A drag ends without its own
		// cancel, the commit of the reset stands
		[[nodiscard]] SharedPtr<engine::reflow::Widget> beginReset() {

			if (this->_default == None || this->_missing) {
				return nullptr;
			}

			// The handler of the eCancel may drop the widget
			auto self = this->shared_from_this();
			_gestureStart = None;
			_track->cancelDrag();
			return self;
		}

		// A span with an endless end gives no positions to drag to
		void lockEndless(ref<const math::dvec2> drawn_) {

			const auto endless = isEndless(drawn_.x) || isEndless(drawn_.y);
			// Nothing to draw, so nothing to drag
			assertd(not endless);
			_track->setLocked(endless);
		}

		// A handler of the track which calls fn_ on the widget. Held during the call, a listener may drop it
		template <class Widget_, class Fn_>
		[[nodiscard]] static auto weakly(ref<const SharedPtr<Widget_>> widget_, Fn_ fn_) {
			return [weak = wptr<Widget_> { widget_ }, fn = ::hg::move(fn_)](const auto... args_) {
				if (const auto widget = weak.lock(); widget != nullptr) {
					fn(*widget, args_...);
				}
			};
		}

		// A drag owns the positions of the handles
		virtual void write(const value_type next_) = 0;

		virtual void showValue() = 0;
	};
}

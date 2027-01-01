#pragma once

#include "InputFloat.hpp"
#include "SliderScale.hpp"
#include "SliderTrack.hpp"
#include "../../Atom/Atom.hpp"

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
		public InheritMeta<Slider, engine::reflow::Input<f64>>,
		public engine::reflow::uikit::Atom<InputFloatDataAttributes, void, void> {
	private:
		friend SharedPtr<Slider> makeSlider(const SliderScale scale_);

	public:
		using this_type = Slider;
		using value_type = f64;

	public:
		Slider(mref<SharedPtr<SliderTrack>> track_, const SliderScale scale_);

		~Slider() override;

	private:
		SharedPtr<SliderTrack> _track;
		SliderScale _scale;
		Opt<math::dvec2> _span;

		Opt<value_type> _gestureStart;
		// A cancel brings it back
		bool _gestureMixed;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	public:
		void onStyleStatesChanged() override;

	public:
		[[nodiscard]] SharedPtr<SliderTrack> track() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		/** Another value cancels a running drag first. */
		void setValue(const value_type next_);

		/** The first step of a drag or a key clears it, gestureDelta() tells the difference. */
		void setMixed(const bool mixed_);

		/** The drawn range inside the limits, unset the limits. A slider with an endless limit needs one. */
		void setSpan(ref<const math::dvec2> span_);

		[[nodiscard]] math::dvec2 span() const noexcept;

		/** value() minus the start of a drag which has sent a step, also between two moves, or of a key; else 0. */
		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isDragging() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

		[[nodiscard]] bool isEditing() const noexcept override;

	public:
		void reset() override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void settleEdit() override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

	private:
		[[nodiscard]] value_type valueOf(const f64 position_) const noexcept;

		[[nodiscard]] value_type stepped(const f64 steps_) const noexcept;

		// Narrowed to the precision and then clamped to the limits, as InputFloat sends it
		[[nodiscard]] value_type constrained(const value_type requested_) const noexcept;

		void moved(const f64 position_, const engine::reflow::InputChangePhase phase_);

		// A key commits on its own, and one that changes nothing sends nothing
		void commitKey(const value_type next_);

		void send(const value_type next_, const engine::reflow::InputChangePhase phase_);

		// A drag owns the position of its handle
		void write(const value_type next_);

		void showValue();
	};

	/**/

	[[nodiscard]] extern SharedPtr<Slider> makeSlider(const SliderScale scale_ = SliderScale::eLinear);
}

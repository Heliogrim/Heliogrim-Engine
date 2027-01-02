#pragma once

#include "SliderGesture.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class DirectionDial;

	/**
	 * Turns a direction { azimuth, elevation } in degrees by mouse and keys on a DirectionDial. The globe is the one
	 * Tab stop; one radius of travel is 90 degrees.
	 */
	class DirectionGlobe :
		public InheritMeta<DirectionGlobe, engine::reflow::Input<math::dvec2>> {
	private:
		friend sptr<DirectionGlobe> makeDirectionGlobe();

	public:
		using this_type = DirectionGlobe;
		using value_type = math::dvec2;

	public:
		explicit DirectionGlobe(sptr<DirectionDial> dial_);

		~DirectionGlobe() override;

	private:
		sptr<DirectionDial> _dial;
		math::dvec2 _value;

		// Gets the travel since the press, with y negated and x turned by _side
		Opt<SliderGesture> _drag;
		f32 _pressX;
		// -1 for a drag which starts while the sun is in the south, so the dot starts off towards the pointer
		f32 _side;

		// Set from the first step of a gesture to its end
		Opt<math::dvec2> _gestureStart;
		// A cancel brings it back
		bool _gestureMixed;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

		[[nodiscard]] math::dvec2 value() const noexcept override;

		/** An unchanged value is a no-op, any other ends an open gesture with its eCancel first. */
		void setValue(const math::dvec2 next_);

		/** Shows a bound value. Does nothing during a drag, a press which has not moved stays open. */
		void follow(ref<const math::dvec2> next_);

		/** The first step of a drag or a key clears it. */
		void setMixed(const bool mixed_);

		[[nodiscard]] bool isDragging() const noexcept;

		/** A press is open, also before the threshold. */
		[[nodiscard]] bool isHeld() const noexcept;

		[[nodiscard]] bool isEditing() const noexcept override;

		/** Ends a gesture, with eCancel and the start value if a value was sent. */
		void cancelDrag();

		/** value() minus the start of a gesture which has sent a value, the azimuth the shortest way; else 0. */
		[[nodiscard]] math::dvec2 gestureDelta() const noexcept;

		[[nodiscard]] sptr<DirectionDial> dial() const noexcept;

		[[nodiscard]] engine::reflow::Widget::listen_handle_type onInputChange(
			engine::reflow::Widget::listen_fn_type<engine::reflow::InputChangeEvent> listenFn_
		);

	public:
		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void settleEdit() override;

		void onStyleStatesChanged() override;

	public:
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnBlur(ref<const FocusEvent> event_) override;

	private:
		void build();

		[[nodiscard]] bool isPressable() const noexcept;

		void show(ref<const math::dvec2> value_);

		// Opens the gesture with its first value
		void step(ref<const math::dvec2> next_, const engine::reflow::InputChangePhase phase_);

		void endDrag(const bool commit_);

		void emit(const engine::reflow::InputChangePhase phase_);
	};

	[[nodiscard]] extern sptr<DirectionGlobe> makeDirectionGlobe();
}

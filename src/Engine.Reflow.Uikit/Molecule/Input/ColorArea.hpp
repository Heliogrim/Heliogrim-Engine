#pragma once

#include "SliderGesture.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class GradientPaint;
	class Surface;

	/**
	 * The area of saturation (x, from the left) and value (y, from the bottom) of one hue. The area is the one Tab
	 * stop and takes the mouse and the keys; the centre of the handle moves over all of it and hangs over the edges.
	 */
	class ColorArea :
		public InheritMeta<ColorArea, Stack> {
	private:
		friend SharedPtr<ColorArea> makeColorArea();

	public:
		using this_type = ColorArea;

	public:
		ColorArea();

		~ColorArea() override;

	private:
		math::dvec2 _position;
		f64 _hue;
		// Gets the pointer with y negated, so it counts y upwards
		Opt<SliderGesture> _drag;
		bool _locked;

		SharedPtr<GradientPaint> _huePaint;
		SharedPtr<Surface> _handle;

	public:
		std::function<void(math::dvec2 position_, InputChangePhase phase_)> onMove;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

		void setAreaPosition(ref<const math::dvec2> position_);

		// Not position(), which is the virtual one of the layout
		[[nodiscard]] math::dvec2 areaPosition() const noexcept;

		void setHue(const f64 degrees_);

		/** No press, no focus and no keys, without the look of a disabled widget. */
		void setLocked(const bool locked_);

		/** A press is open, also before the threshold. */
		[[nodiscard]] bool isHeld() const noexcept;

		[[nodiscard]] bool isDragging() const noexcept;

		/** Ends a gesture, with eCancel and the start position if a position was sent. */
		// An owner calls this before it removes the area, a removal ends no drag
		void cancelDrag();

	public:
		void onStyleStatesChanged() override;

		void applyLayout(ref<ReflowState> state_) override;

	public:
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnBlur(ref<const FocusEvent> event_) override;

	private:
		void build();

		void paintHue();

		void paintHandle();

		// Offset and size of the content
		[[nodiscard]] std::pair<math::vec2, math::vec2> innerBox() const noexcept;

		void moveTo(ref<const math::dvec2> position_);

		void moveDragged(ref<const math::dvec2> position_);

		void endDrag(const bool commit_);

		void emit(const math::dvec2 position_, const InputChangePhase phase_);
	};

	[[nodiscard]] extern SharedPtr<ColorArea> makeColorArea();
}

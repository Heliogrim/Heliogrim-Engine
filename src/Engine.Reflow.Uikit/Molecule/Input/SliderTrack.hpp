#pragma once

#include "SliderGesture.hpp"
#include "SliderTrackNames.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class SliderHandle;
	class Surface;

	/**
	 * A bar with fills and handles at positions 0..1, and everything the mouse does on them. A handle moves its centre
	 * over the travel, which is the content width without the width of a handle.
	 */
	class SliderTrack :
		public InheritMeta<SliderTrack, Stack> {
	private:
		friend class SliderHandle;
		friend SharedPtr<SliderTrack> makeSliderTrack(ref<const SliderTrackNames>, const u32, SharedPtr<Surface>);

	public:
		using this_type = SliderTrack;

	private:
		struct Drag {
			u32 handle = 0u;
			// Along x, y stays 0
			SliderGesture gesture {};
		};

	public:
		SliderTrack(ref<const SliderTrackNames> names_, const u32 handles_);

		~SliderTrack() override;

	private:
		SliderTrackNames _names;
		Vector<f64> _positions;
		Vector<std::pair<f64, f64>> _fills;
		// Per handle, where the mouse may take it
		Vector<std::pair<f64, f64>> _bounds;
		Opt<Drag> _drag;
		bool _locked;
		// The leading handles which are shown and take input
		u32 _used;

		SharedPtr<Surface> _bar;
		Vector<SharedPtr<Surface>> _fillSurfaces;
		Vector<SharedPtr<SliderHandle>> _handles;

	public:
		std::function<void(u32 handle_, f64 position_, InputChangePhase phase_)> onMove;
		std::function<void(u32 handle_, f64 steps_)> onStep;
		// Home is the lower edge, End the upper one
		std::function<void(u32 handle_, bool upper_)> onEdge;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		// The position of a handle overloads it, the one of the layout stays reachable
		using Stack::position;

		void setPosition(const u32 handle_, const f64 position_);

		[[nodiscard]] f64 position(const u32 handle_) const noexcept;

		void setFill(const u32 fill_, const f64 low_, const f64 high_);

		void setBounds(const u32 handle_, const f64 low_, const f64 high_);

		/** 1 to all handles, the others are hidden. The caller moves a focus out of those. */
		void setUsed(const u32 handles_);

		void setMixed(const u32 handle_, const bool mixed_);

		/** No press, no focus and no keys, without the look of a disabled widget. */
		void setLocked(const bool locked_);

		/**
		 * A press is open, also before the threshold. A track removed in the middle of a press stays held until
		 * cancelDrag() or a loss of focus.
		 */
		[[nodiscard]] bool isHeld() const noexcept;

		[[nodiscard]] bool isDragging() const noexcept;

		[[nodiscard]] Opt<u32> dragged() const noexcept;

		/** Ends a gesture, with eCancel and the start position if a position was sent. */
		// An owner calls this before it removes the track, a removal ends no drag
		void cancelDrag();

		[[nodiscard]] SharedPtr<SliderHandle> handle(const u32 index_) const;

		[[nodiscard]] f32 travel() const noexcept;

	public:
		// The x of the centre of a handle at position_
		[[nodiscard]] f32 centreOf(const f64 position_) const noexcept;

		void onStyleStatesChanged() override;

		void applyLayout(ref<ReflowState> state_) override;

	public:
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

	private:
		void build(SharedPtr<Surface> bar_);

		[[nodiscard]] f32 handleWidth() const noexcept;

		// The handle a press at x_ takes
		[[nodiscard]] u32 pickHandle(const f32 x_) const noexcept;

		// Where a handle may go
		[[nodiscard]] f64 bounded(const u32 handle_, const f64 position_) const noexcept;

		void moveTo(u32 handle_, f64 position_);

		void moveDragged(const f64 position_);

		void endDrag(const bool commit_);

		void emit(const u32 handle_, const f64 position_, const InputChangePhase phase_);

		void blurred(ref<const SliderHandle> handle_);

		[[nodiscard]] EventReply keyDown(ref<const SliderHandle> handle_, ref<const KeyboardEvent> event_);
	};

	/** bar_ takes the place of the own surface of the component names_.bar. */
	[[nodiscard]] extern SharedPtr<SliderTrack> makeSliderTrack(
		ref<const SliderTrackNames> names_,
		const u32 handles_,
		SharedPtr<Surface> bar_ = nullptr
	);

	/** A track with one fill and the component styles of the slider inputs. */
	[[nodiscard]] extern SharedPtr<SliderTrack> makeInputSliderTrack(const u32 handles_);
}

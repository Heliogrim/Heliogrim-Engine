#pragma once

#include "TextEditInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * A held press of a handle on up to two axes: the threshold, the start and an anchor per axis. The owner keeps
	 * it as long as the press is open and bounds the targets.
	 */
	class SliderGesture {
	public:
		// The limits of each axis, an infinite one is none
		explicit SliderGesture(
			ref<const math::dvec2> low_ = { 0., 0. },
			ref<const math::dvec2> high_ = { 1., 1. }
		) noexcept;

	private:
		math::dvec2 _low;
		math::dvec2 _high;

		math::vec2 _pointer;
		// Set once the threshold is passed, or by a jump
		bool _active;
		// Set by the owner with the first eLive, only then the end of the gesture is sent
		bool _live;
		math::dvec2 _start;
		ScrubAnchor _anchorX;
		ScrubAnchor _anchorY;

	public:
		void press(const math::vec2 pointer_) noexcept;

		/** For a press beside the handle: the drag is on at once and counts from to_. */
		void jump(ref<const math::dvec2> start_, ref<const math::dvec2> to_, const u32 modifier_) noexcept;

		/**
		 * None below the threshold, the first call above it reads current_ as start. travel_ is the length of each
		 * axis in pixels, an axis without one keeps current_.
		 */
		[[nodiscard]] Opt<math::dvec2> move(
			const math::vec2 pointer_,
			ref<const math::dvec2> current_,
			const math::vec2 travel_,
			const u32 modifier_
		) noexcept;

		void markLive() noexcept;

		[[nodiscard]] ref<const math::dvec2> start() const noexcept;

		[[nodiscard]] bool isActive() const noexcept;

		[[nodiscard]] bool isLive() const noexcept;
	};
}

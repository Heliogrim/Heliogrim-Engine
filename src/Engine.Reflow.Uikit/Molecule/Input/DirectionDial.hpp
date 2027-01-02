#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class Surface;
	class Text;

	/**
	 * A small globe which draws a direction. It only draws, it takes no input.
	 */
	class DirectionDial :
		public InheritMeta<DirectionDial, Stack> {
	public:
		using this_type = DirectionDial;

	public:
		DirectionDial();

		~DirectionDial() override;

	private:
		// Azimuth and elevation in degrees
		math::dvec2 _angles;
		bool _mixed;
		bool _shown;

		sptr<Surface> _face;
		// Never drawn: the style of each gives the colour and the width of its lines
		sptr<Surface> _grid;
		sptr<Surface> _needle;
		sptr<Surface> _dot;
		sptr<Text> _letter;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		void build();

		/** A non-finite angle counts as not shown. */
		void setAngles(ref<const math::dvec2> angles_);

		[[nodiscard]] math::dvec2 angles() const noexcept;

		/** No needle, and an empty dot in the middle. */
		void setMixed(const bool mixed_);

		/** False for a missing value: no needle and no dot. */
		void setShown(const bool shown_);

		[[nodiscard]] f32 radius() const noexcept;

		[[nodiscard]] sptr<Surface> face() const noexcept;

	public:
		void onStyleStatesChanged() override;

		void applyLayout(ref<ReflowState> state_) override;

		void render(const ptr<ReflowCommandBuffer> cmd_) override;

	private:
		[[nodiscard]] bool isFront() const noexcept;

		[[nodiscard]] bool hasMarks() const noexcept;

		// Swaps the needle and the dot to the components of the side they are on
		void restyleMarks();

		void drawGrid(const ptr<ReflowCommandBuffer> cmd_) const;

		void drawMarks(const ptr<ReflowCommandBuffer> cmd_) const;

		void drawNeedle(const ptr<ReflowCommandBuffer> cmd_) const;
	};

	[[nodiscard]] extern sptr<DirectionDial> makeDirectionDial();
}

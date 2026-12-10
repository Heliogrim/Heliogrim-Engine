#pragma once

#include <Engine.Reflow.Uikit/Atom/Paint.hpp>

#include "DockSide.hpp"
#include "DockTree.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The five drop targets (left, right, top, bottom, centre) drawn over one stack.
	 */
	class DropMarkers final :
		public Paint {
	public:
		using this_type = DropMarkers;

	public:
		DropMarkers();

		~DropMarkers() override;

		[[nodiscard]] string getTag() const noexcept override;

	public:
		/** Marker bounds {min, max} for a stack occupying the given rectangle; markers scale with the stack so they always fit. */
		[[nodiscard]] static std::pair<math::vec2, math::vec2> rectOf(const DockSide side_, const math::vec2 offset_, const math::vec2 size_);

		[[nodiscard]] static Opt<DockSide> hit(const math::vec2 offset_, const math::vec2 size_, const math::vec2 point_);

	public:
		void render(const ptr<ReflowCommandBuffer> cmd_) override;
	};
}

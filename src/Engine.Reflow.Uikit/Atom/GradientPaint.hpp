#pragma once

#include "../Desc/Surface.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * A gradient along one axis in a rounded box. The component style gives box and corner radius,
	 * of its tint only the alpha is used.
	 */
	class GradientPaint :
		public InheritMeta<GradientPaint, Surface> {
	public:
		explicit GradientPaint(const ReflowAxis axis_);

		~GradientPaint() override;

	private:
		ReflowAxis _axis;
		Vector<engine::color> _stops;

	public:
		/** At least two, evenly spaced, channels in 0..255. */
		void setStops(Vector<engine::color> stops_);

	public:
		[[nodiscard]] string getTag() const noexcept override;

		void render(const ptr<ReflowCommandBuffer> cmd_) override;
	};

	[[nodiscard]] sptr<GradientPaint> makeGradientPaint(const StringView component_, const ReflowAxis axis_);
}

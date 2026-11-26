#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render {
	/** What a render target needs of a graph based renderer; the legacy `Renderer` path does not go through it. */
	class FrameDriver {
	public:
		using this_type = FrameDriver;

	public:
		virtual ~FrameDriver() = default;

		/**
		 * Must run on a fiber, one call per target key at a time.
		 *
		 * @returns whether a graph rendered; false while its compile is pending.
		 */
		[[nodiscard]] virtual bool frame(u64 targetKey_, math::uivec2 extent_, u64 frame_) = 0;

		/** Frees what the driver keeps for the target; no frame of it may run. */
		virtual void release(u64 targetKey_) = 0;
	};
}

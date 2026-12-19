#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "RenderTargetKey.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::scene {
	class SceneView;
}

namespace hg::engine::render {
	/** Low bits of `FrameRequest::targetIdentity` holding the swapchain image index; the bits above are the swapchain serial. */
	inline constexpr u64 targetIdentityIndexBits = 8uLL;

	/** One frame of a render target, as its driver records it. */
	struct FrameRequest {
		RenderTargetKey targetKey;
		math::uivec2 extent;
		u64 frame;
		/* the acquired swapchain image; rests in `targetLayout` after the frame */
		vk::Image targetImage;
		vk::ImageView targetView;
		vk::Format targetFormat;
		/* ePresentSrcKHR for a surface, eShaderReadOnlyOptimal for a viewport swapchain */
		vk::ImageLayout targetLayout;
		/* content serial (swapchain serial << 8 | index), never a pointer */
		u64 targetIdentity;
		nmpt<const graphics::scene::SceneView> sceneView;
		/* acquire signal (+ consumer waits added by the driver) */
		Vector<vk::Semaphore> waits;
		/* handed to presentNext */
		Vector<vk::Semaphore> signals;
	};

	/** What a render target needs of a graph based renderer. */
	class FrameDriver {
	public:
		using this_type = FrameDriver;

	public:
		virtual ~FrameDriver() = default;

		/**
		 * Must run on a fiber, one call per target key at a time. Waits `waits` and signals `signals` of the request
		 * even when nothing rendered.
		 *
		 * @returns whether a graph rendered; false while its compile is pending.
		 */
		[[nodiscard]] virtual bool frame(ref<FrameRequest> request_) = 0;

		/** Frees what the driver keeps for the target; no frame of it may run. */
		virtual void release(const RenderTargetKey targetKey_) = 0;
	};
}

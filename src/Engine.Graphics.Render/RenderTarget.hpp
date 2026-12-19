#pragma once

#include <Engine.Common/Sal.hpp>
#include <Engine.Graphics/vkinc.hpp>
#include <Engine.Graphics.Render/FrameDriver.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::graphics {
	class Camera;
	class Device;
	class Surface;
	class Swapchain;
}

namespace hg::engine::graphics::scene {
	class SceneView;
}

namespace hg::engine::graphics {
	struct TransitionResult {
		smr<Swapchain> pendingSwapchain;
	};

	class RenderTarget {
	public:
		using this_type = RenderTarget;

	public:
		RenderTarget(mref<sptr<Device>> device_, mref<smr<render::FrameDriver>> driver_);

		RenderTarget(mref<this_type>) = delete;

		RenderTarget(cref<this_type>) = delete;

		~RenderTarget();

	private:
		sptr<Device> _device;

	private:
		smr<render::FrameDriver> _driver;
		/* the driver's target key; generated, never an address, so a later target never meets a release still queued for this one */
		render::RenderTargetKey _key;
		std::atomic_flag _driving;

		/** One present wait per swapchain image, signalled by the driver's frame. */
		Vector<vk::Semaphore> _presentSignals;
		/* the swapchain serial `_presentSignals` belong to; a replaced swapchain drops its presented images unwaited, so their signals cannot be reused */
		u64 _presentSignalsSerial = 0uLL;
		// shortcut: signals of replaced swapchains live until the target dies (a few per resize); hand them to the frame retire queue (B) once it exists
		Vector<vk::Semaphore> _retiredSignals;

		/** Bumped per swapchain transition; the high bits of the target identity, so it is never 0. */
		u64 _swapchainSerial;
		std::atomic_uint64_t _frames;

	public:
		/**
		 * Acquires a swapchain image, records one frame into it through the graph driver and presents it; must run on a fiber.
		 *
		 * @returns False when no driver or swapchain is bound, a frame of this target is still running, no image was acquired, or nothing was rendered.
		 */
		[[nodiscard]] bool drive(const u64 frame_);

		/** The frame number for the next `drive`, counted per target. */
		[[nodiscard]] u64 nextFrame() noexcept;

	public:
		[[nodiscard]] sptr<Device> device() const noexcept;

	private:
		smr<const scene::SceneView> _sceneView;

		// Keeps the old object alive until the transition completes
		smr<const scene::SceneView> _previousSceneView;
		bool _sceneViewPending;

	public:
		void transitionToSceneView(
			mref<smr<const scene::SceneView>> sceneView_
		);

		[[nodiscard]] smr<const scene::SceneView> getSceneView() const noexcept;

	private:
		smr<Swapchain> _swapchain;
		nmpt<Surface> _surface;

		// Keeps the old object alive until the transition completes
		smr<Swapchain> _previousSwapchain;
		bool _swapchainPending;

	public:
		[[nodiscard]] Result<TransitionResult, std::runtime_error> transitionToTarget(
			_In_ ref<Surface> surface_,
			FnRef<smr<Swapchain>(mref<smr<Swapchain>> prev_)> transitionFn_
		);

		[[nodiscard]] Result<TransitionResult, std::runtime_error> transitionToTarget(
			mref<smr<Swapchain>> nextSwapchain_
		);

		[[nodiscard]] smr<Swapchain> getSwapChain() const noexcept;

		[[nodiscard]] u8 supportedFramesAhead() const noexcept;

	private:
		/**
		 * Internal attributes for behaviour modification
		 */
		bool _onTheFlight;

	private:
		// Atomic for race freedom only: written by window/viewport teardown, read off-lock by the render tick; it publishes no data, so relaxed.
		std::atomic_bool _active;

	public:
		/**
		 *
		 */
		[[nodiscard]] bool ready() const noexcept;

		[[nodiscard]] bool active() const noexcept;

		/**
		 * Set this render target active or inactive
		 *
		 * @param active_ Flag to set
		 *
		 * @returns True when active state has changed, otherwise false.
		 */
		bool setActive(const bool active_);

	public:
		void setup();
	};
}

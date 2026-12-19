#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::graphics::scene {
	class SceneView;
}

namespace hg::engine::render::graph {
	class FallbackImage;

	/** One run of UI triangles under one scissor and one image; `imageView` 0 samples `UiInputs::defaultImage`. */
	struct UiDraw {
		u32 firstIndex = 0uL;
		u32 indexCount = 0uL;
		vk::Rect2D scissor {};
		u64 imageView = 0uLL;
	};

	/** The captured UI of one frame: opaque and alpha draws share one vertex and one index buffer, positions in target pixels. */
	struct UiInputs {
		nmpt<const graphics::VertexBufferView> vertices = nullptr;
		nmpt<const graphics::IndexBufferView> indices = nullptr;
		Vector<UiDraw> opaque {};
		Vector<UiDraw> alpha {};
		/** The raw `VkImageView` sampled by an untextured draw. */
		u64 defaultImage = 0uLL;
	};

	/**
	 * Captures the reflow window of a scene view into `UiInputs`: opaque and alpha runs share host visible vertex and index
	 * buffers it owns, the alpha indices follow the opaque ones and are rebased by the opaque vertex count.
	 */
	class ReflowCapture {
	public:
		using this_type = ReflowCapture;

	public:
		explicit ReflowCapture(sptr<graphics::Device> device_);

		ReflowCapture(ref<const this_type>) = delete;

		~ReflowCapture();

	public:
		/** The view of a 1x1 white image the capture owns, for `UiInputs::defaultImage`. */
		[[nodiscard]] u64 defaultImage() const noexcept;

		/** Captures the whole window each frame, since the fragment clears its target; no draws when the view has no `UISceneModel`. */
		void fill(const RenderTargetKey targetKey_, ref<const graphics::scene::SceneView> view_, ref<UiInputs> inputs_, ref<FrameSync> sync_);

		/** Captures `window_` into the target's retained record buffer; `fill` from a view goes through it. */
		void fill(const RenderTargetKey targetKey_, ref<reflow::Window> window_, ref<UiInputs> inputs_, ref<FrameSync> sync_);

		/**
		 * Uploads recorded reflow commands; `fill` from a view goes through it, so a test can feed commands without a window.
		 * Appends the image waits (fragment stage) and signals of `records_` to `sync_`.
		 */
		void fill(const RenderTargetKey targetKey_, ref<reflow::ReflowCommandBuffer> records_, ref<UiInputs> inputs_, ref<FrameSync> sync_);

		/** Frees the upload ring of `targetKey_`; its frames must have retired. */
		void release(const RenderTargetKey targetKey_);

	private:
		struct Upload {
			graphics::Buffer buffer {};
			graphics::VertexBufferView vertexView {};
			graphics::IndexBufferView indexView {};
			/* the buffer a growth replaced; it may still be in flight, so it dies at this slot's next use */
			graphics::Buffer retired {};
		};

		/* shortcut: a ring of 3 per kind assumes at most 3 frames in flight per target, key it on the frame timeline once the driver exposes it */
		struct Ring {
			std::array<Upload, 3uz> vertices {};
			std::array<Upload, 3uz> indices {};
			u32 next = 0uL;
			/* retained across frames, so its capacity settles at the target's steady state */
			reflow::ReflowCommandBuffer records {};
		};

	private:
		sptr<graphics::Device> _device;
		uptr<FallbackImage> _white;
		/* ring buffers get their own device memory: pooled suballocations share one, which cannot be mapped twice */
		uptr<graphics::memory::VkAllocator> _dedicated;
		DenseMap<RenderTargetKey, uptr<Ring>> _rings;

	private:
		static void destroyRing(ref<Ring> ring_);

		void upload(ref<Upload> into_, std::span<const std::byte> first_, std::span<const std::byte> second_, vk::BufferUsageFlags usage_);

	public:
		/** The target's retained record buffer, created on first use; test-only seam for pinning its retention. */
		[[nodiscard]] ref<reflow::ReflowCommandBuffer> recordsOf(const RenderTargetKey targetKey_);

		/** How many targets hold an upload ring, for tests. */
		[[nodiscard]] size_t rings() const noexcept;
	};
}

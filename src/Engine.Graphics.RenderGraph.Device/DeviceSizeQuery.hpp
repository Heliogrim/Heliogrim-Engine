#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** Scene item count by `SizeRule::countName`, from the frame's scene view. */
	using SceneCounts = std::function<u64(StringView)>;

	/**
	 * The image views of one image, created on first use (workers record concurrently) and destroyed before the image.
	 * shortcut: 2D, 2D array, 3D and (`ImageDesc::cube`, exactly 6 layers) cube views.
	 */
	class ViewCache {
	public:
		ViewCache(sptr<graphics::Device> device_, const vk::Image image_, ref<const ImageDesc> desc_, ref<const TargetExtent> target_);

		ViewCache(ref<const ViewCache>) = delete;

		~ViewCache();

		/** Test hook: how many caches were destroyed so far. */
		[[nodiscard]] static u32 destroyedCount() noexcept;

	private:
		sptr<graphics::Device> _device;
		vk::Image _image;
		vk::Format _format;
		u32 _layers;
		u32 _mips;
		bool _cube;
		bool _volume;
		static inline std::atomic_uint32_t _destroyed = 0u;
		concurrent::SpinMutex _lock;
		std::map<std::array<u32, 5>, vk::ImageView> _views;

	public:
		/** The handle of `view_` is ignored; the cache belongs to one image. */
		[[nodiscard]] vk::ImageView get(ref<const ResourceView> view_);

		[[nodiscard]] vk::Format format() const noexcept { return _format; }

		[[nodiscard]] u32 layers() const noexcept { return _layers; }

		[[nodiscard]] u32 mips() const noexcept { return _mips; }

		[[nodiscard]] bool cube() const noexcept { return _cube; }
	};

	struct DeviceResource {
		vk::Image image;
		vk::Buffer buffer;
		/* null for a resource the caller imports without views */
		ptr<ViewCache> views = nullptr;
		/* buffer size in bytes; required for imported buffers (the renderer rejects 0) */
		u64 size = 0uLL;
	};

	/** Answers with `vkGetDeviceImageMemoryRequirements` and the buffer equivalent, no object is created. */
	class DeviceSizeQuery final :
		public SizeQuery {
	public:
		DeviceSizeQuery(sptr<graphics::Device> device_, SceneCounts counts_);

	private:
		sptr<graphics::Device> _device;
		SceneCounts _counts;

	public:
		/** Count a `SizeRule` resolves against: target pixels or scene items. */
		[[nodiscard]] u64 countOf(ref<const SizeRule> rule_, ref<const TargetExtent> target_) const;

		[[nodiscard]] MemoryRequirement of(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) override;

		/** Creates the unbound image or buffer of an image or buffer description; sets, acceleration structures are not placed. */
		[[nodiscard]] DeviceResource create(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) const;

		void destroy(ref<DeviceResource> resource_) const;
	};
}

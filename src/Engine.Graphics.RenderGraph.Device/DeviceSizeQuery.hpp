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

	struct DeviceResource {
		vk::Image image;
		vk::Buffer buffer;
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

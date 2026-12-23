#pragma once

#include "../API/__vkFwd.hpp"
#include "../Command/VkTimeline.hpp"
#include "../Memory/AllocatedMemory.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	/**
	 * Forward Declaration Device.
	 *
	 * @author Julius
	 * @date 23.12.2026
	 */
	class Device;

	/** The binding of a class is its value; matches `ir::bindlessIds` of Engine.Accel.Lang `Layout.hpp`. */
	enum class BindlessClass :
		u8 {
		eTexture2D,
		eTexture2DArray,
		eTextureCube,
		eTexture3D,
		eSampler
	};

	// shortcut: defaults in code, no project setting facility; move to the project setting when one exists (W16.1 re-measures the defaults)
	struct BindlessCapacity {
	public:
		[[nodiscard]] bool operator==(ref<const BindlessCapacity>) const noexcept = default;

	public:
		u32 texture2D = 65536uL;
		u32 texture2DArray = 4096uL;
		u32 textureCube = 4096uL;
		u32 texture3D = 4096uL;
		u32 samplers = 256uL;

	public:
		[[nodiscard]] u32 boundOf(const BindlessClass cls_) const noexcept;
	};

	/** wanted_ cut to the update-after-bind limits of the device; texture2D absorbs the sampled image cut. */
	[[nodiscard]] Result<BindlessCapacity, String> clampBindless(
		ref<const BindlessCapacity> wanted_,
		ref<const vk::PhysicalDeviceVulkan12Properties> props_
	) noexcept;

	// shortcut: one timeline per tag, the caller passes the last reader's; a slot read on two timelines needs a tag per timeline (queue lanes)
	struct RetireTag {
		nmpt<driver::vk::VkTimeline> timeline;
		u64 value;
	};

	/**
	 * The device-owned update-after-bind set of all sampled textures and samplers.
	 *
	 * @details A live slot is never rewritten: a changed view is `add`, table swap, then `free` of the old slot with
	 *	the tag of its last reader. The owner calls `collect` once per frame. The caller owns the timeline of a tag, so
	 *	it must await and collect its pending frees before destroying that timeline; the destructor never reads tags
	 *	and requires an idle device.
	 */
	class BindlessSet {
	public:
		inline constexpr static u32 classCount = 5uL;
		inline constexpr static u32 textureClassCount = 4uL;

	private:
		struct Fallback {
			VkImage image = nullptr;
			uptr<memory::AllocatedMemory> memory;
			VkImageView view = nullptr;
		};

		struct Pending {
			BindlessClass cls;
			u32 slot;
			RetireTag tag;
			VkImageView ownedView;
		};

	public:
		/** Panics if wanted_ cannot be clamped to the device limits; submits and waits once. */
		BindlessSet(ref<Device> device_, ref<const BindlessCapacity> wanted_);

		BindlessSet(ref<const BindlessSet>) = delete;

		BindlessSet(mref<BindlessSet>) = delete;

		~BindlessSet();

	private:
		ptr<Device> _device;
		BindlessCapacity _bounds;

		VkDescriptorSetLayout _layout = nullptr;
		VkDescriptorPool _pool = nullptr;
		VkDescriptorSet _set = nullptr;

		std::array<Fallback, textureClassCount> _fallbacks {};
		VkSampler _fallbackSampler = nullptr;

		/* Guards the free lists, high-water marks, pending frees and writes into the set. */
		concurrent::SpinMutex _mtx;
		std::array<std::deque<u32>, classCount> _free;
		std::array<u32, classCount> _highWater {};
		Vector<Pending> _pending;

	public:
		[[nodiscard]] u32 add(const BindlessClass cls_, const VkImageView view_);

		[[nodiscard]] u32 add(const VkSampler sampler_);

		void free(const BindlessClass cls_, const u32 slot_, const RetireTag tag_, const VkImageView ownedView_ = nullptr);

		/** Recycles every freed slot whose tag is reached; returns their number. */
		u32 collect();

		[[nodiscard]] VkDescriptorSetLayout layout() const noexcept;

		[[nodiscard]] VkDescriptorSet set() const noexcept;

		[[nodiscard]] ref<const BindlessCapacity> bounds() const noexcept;

	private:
		void createSet();

		void createFallbacks();

		/** Null-safe, so a partially constructed set can run it. */
		void destroyResources() noexcept;

		[[nodiscard]] u32 acquire(const BindlessClass cls_);

		void write(const BindlessClass cls_, const u32 slot_, const VkImageView view_, const VkSampler sampler_);
	};
}

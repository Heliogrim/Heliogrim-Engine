#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::driver::vk {
	/** Descriptors one set may hold per type, in pool order: sampled image, sampler, combined, uniform buffer, storage buffer, storage image. */
	using VkDescriptorDemand = std::array<u32, 6uz>;

	/**
	 * @details Frame-scoped descriptor set allocator. Pools carry no flags (no free, no update-after-bind);
	 *	when the current pool is exhausted a pool of double the size is added. `reset()` recycles every pool.
	 */
	class VkDescriptorArena {
	public:
		using this_type = VkDescriptorArena;

	public:
		explicit VkDescriptorArena(ref<const ::vk::Device> device_);

		VkDescriptorArena(ref<const this_type>) = delete;

		VkDescriptorArena(mref<this_type> other_) noexcept;

		~VkDescriptorArena();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type> other_) noexcept;

	private:
		VkDevice _device;
		Vector<VkDescriptorPool> _pools;
		Vector<u32> _maxSets;
		Vector<VkDescriptorDemand> _share;
		std::size_t _current = 0uz;
		u32 _createFlags = 0uL;
		u32 _nextScale = 1uL;
		std::size_t _failedAttempts = 0uz;

	private:
		void grow(const u32 minSets_, ref<const VkDescriptorDemand> demand_);

		void destroy() noexcept;

	public:
		/**
		 * @param demand_ Largest per-type descriptor count of any requested set; pools created for this request are sized to fit it.
		 * @throws vk::SystemError on errors other than pool exhaustion, and when a fresh pool sized for the request still fails.
		 */
		void allocate(
			std::span<const VkDescriptorSetLayout> layouts_,
			std::span<VkDescriptorSet> out_,
			ref<const VkDescriptorDemand> demand_ = {}
		);

		void reset();

		[[nodiscard]] std::size_t poolCount() const noexcept;

		/** @returns How many allocation attempts the driver rejected (test hook; skipped pools are never attempted). */
		[[nodiscard]] std::size_t failedAttempts() const noexcept;

		/** @returns The creation flags every pool was made with (test hook; none are used). */
		[[nodiscard]] u32 poolCreateFlags() const noexcept;
	};
}

#pragma once
#include <Engine.Common/Sal.hpp>

#include "__fwd.hpp"
#include "BufferObject.hpp"
#include "SparseBufferPage.hpp"
#include "../API/VkFlagStore.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * TODO: Add support for software sparse buffer using underlying memory pages
	 *  TODO: Each page has a defined size which might be mappable to any left memory sequence
	 *  TODO: If hardware/driver doesn't support sparse technology, switch to software solution
	 *  TODO: Software solution for sparse set requires indirection buffer to handle sequences
	 */

	class SparseBuffer :
		public InheritMeta<SparseBuffer, BufferObject> {
	public:
		using this_type = SparseBuffer;

	public:
		SparseBuffer() noexcept;

		SparseBuffer(
			mref<uptr<VirtualMemory>> memory_,
			u64 bufferSize_,
			cref<vk::Buffer> buffer_,
			cref<vk::BufferUsageFlags> usageFlags_
		) noexcept;

		SparseBuffer(cref<this_type>) = delete;

		SparseBuffer(mref<this_type> other_) noexcept;

		~SparseBuffer() override;

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type> other_) noexcept;

	private:
		/**
		 * Will free backing resources and destroy buffer object
		 */
		void tidy();

	private:
		u64 _bufferSize;
		uptr<VirtualMemory> _memory;

	public:
		[[nodiscard]] nmpt<const VirtualMemory> memory() const noexcept;

		[[nodiscard]] nmpt<VirtualMemory> memory() noexcept;

	private:
		Vector<uptr<SparseBufferPage>> _pages;

	public:
		[[nodiscard]] u64 size() const noexcept;

		[[nodiscard]] u64 memorySize() const noexcept;

		[[nodiscard]] u64 memoryResidentialSize() const noexcept;

	private:
		VkBuffer _vkBuffer = nullptr;
		VkFlagStore<vk::BufferUsageFlagBits> _vkBufferUsageFlags {};

	public:
		[[nodiscard]] vk::Buffer vkBuffer() const noexcept;

		[[nodiscard]] vk::BufferUsageFlags vkBufferUsageFlags() const noexcept;

	private:
		// TODO:
		bool _changed;

	public:
		/**
		 * Add a new page to this virtual buffer
		 *
		 * @author Julius
		 * @date 06.01.2022
		 *
		 * @param size_ The size of bytes of the resource to store at the new page.
		 * @param offset_ The range from the start where to insert the resource in bytes.
		 *
		 * @returns A pointer to the newly created virtual buffer page or nullptr.
		 */
		nmpt<SparseBufferPage> addPage(const u64 size_, const u64 offset_);

		/**
		 * Adds pages of the memory's alignment at the end and loads them, until there are `pageCount_`.
		 *
		 * @returns False if a page got no memory; then none of the new pages is kept.
		 */
		[[nodiscard]] bool growPages(const u64 pageCount_);

		[[nodiscard]] u64 getPageCount() const noexcept;

	private:
		void assureTiledPages(
			const u64 offset_,
			const u64 size_
		);

		void selectPages(
			const u64 offset_,
			const u64 size_,
			_Inout_ ref<Vector<nmpt<SparseBufferPage>>> pages_
		);

	public:
		/**
		 * Create an sub-resource view of this virtual buffer
		 *
		 * @author Julius
		 * @date 03.08.20222
		 *
		 * @returns A unique pointer to the created view
		 */
		[[nodiscard]] uptr<SparseBufferView> makeView(
			const u64 offset_,
			const u64 size_
		);

	private:
		Vector<vk::SparseMemoryBind> _bindings;

	public:
		/**
		 * Replaces the pending binds with those of the pages from `firstPage_` on (in the order they were added).
		 */
		void updateBindingData(const u64 firstPage_ = 0uLL);

	public:
		void enqueueBinding(const ptr<CommandQueue> queue_);

		void enqueueBinding(
			const ptr<CommandQueue> queue_,
			cref<Vector<vk::Semaphore>> waits_,
			cref<Vector<vk::Semaphore>> signals_
		);

		// TODO: Remove / Deprecated
		void enqueueBindingSync(const ptr<CommandQueue> queue_);

	public:
		/** Test hook: the binds the next enqueue submits. */
		[[nodiscard]] ref<const Vector<vk::SparseMemoryBind>> bindings() const noexcept;
	};
}

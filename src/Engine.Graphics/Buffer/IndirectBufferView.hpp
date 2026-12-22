#pragma once

#include "__fwd.hpp"
#include "../API/__vkFwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	enum class IndirectViewError : u8 {
		eNone,
		eMisalignedOffset,
		eMisalignedStride,
		eStrideTooSmall,
		eOutOfRange,
		eMissingIndirectUsage
	};

	/**
	 * Validates indirect arguments (VUID-vkCmdDispatchIndirect-buffer-02709, -offset-02710, -offset-00407, -drawCount-00487/00488).
	 */
	[[nodiscard]] IndirectViewError checkIndirect(
		const u64 bufferSize_,
		const bool indirectUsage_,
		const u64 offset_,
		const u32 count_,
		const u32 stride_,
		const u32 commandSize_
	) noexcept;

	/**
	 * Factories panic on a violated rule, the caller cannot act on it.
	 */
	struct IndirectBufferView {
	public:
		using this_type = IndirectBufferView;

		/** Equals `sizeof(VkDrawIndirectCommand)`, which needs the full Vulkan headers. */
		constexpr static u32 drawCommandSize = 16uL;

		/** Equals `sizeof(VkDrawIndexedIndirectCommand)`, which needs the full Vulkan headers. */
		constexpr static u32 drawIndexedCommandSize = 20uL;

	public:
		_::VkBuffer buffer;
		u64 offset;
		u32 count;
		u32 stride;
		u32 commandSize;

	public:
		[[nodiscard]] static this_type forDraw(
			ref<const Buffer> buffer_,
			const u64 offset_,
			const u32 count_,
			const u32 stride_ = drawCommandSize
		);

		[[nodiscard]] static this_type forDrawIndexed(
			ref<const Buffer> buffer_,
			const u64 offset_,
			const u32 count_,
			const u32 stride_ = drawIndexedCommandSize
		);

		/** Assumes indirect usage, for callers that only hold a raw handle. */
		[[nodiscard]] static this_type forDrawIndexed(
			_::VkBuffer buffer_,
			const u64 bufferSize_,
			const u64 offset_,
			const u32 count_,
			const u32 stride_ = drawIndexedCommandSize
		);

		/** Assumes indirect usage, for callers that only hold a raw handle. */
		[[nodiscard]] static this_type forDispatch(_::VkBuffer buffer_, const u64 bufferSize_, const u64 offset_);

		[[nodiscard]] static this_type forDispatch(ref<const Buffer> buffer_, const u64 offset_);
	};
}

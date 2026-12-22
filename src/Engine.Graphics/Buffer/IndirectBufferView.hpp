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
	 * The rule `IndirectCountView::forDrawIndexedCount` would reject these arguments for, or nullptr.
	 */
	[[nodiscard]] ptr<const char> checkIndirectCount(
		const u64 commandsSize_,
		const u64 offset_,
		const u32 maxDrawCount_,
		const u32 stride_,
		const u64 countsSize_,
		const u64 countOffset_,
		const u32 drawCountLimit_,
		const u32 deviceMaxDrawIndirectCount_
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

	/**
	 * Indexed indirect draws whose count the GPU writes. Sub-range `i` reads its count at `countOffset + 4 * i`.
	 * Production callers pass `device.limits().maxDrawIndirectCount` as both `drawCountLimit_` and `deviceMaxDrawIndirectCount_`;
	 * a smaller limit forces a split, whose counts only tests write so far.
	 * Writer contract: each GPU-written count must be <= `maxDrawIndirectCount` (VUID-vkCmdDrawIndexedIndirectCount-countBuffer-02717).
	 */
	struct IndirectCountView {
	public:
		using this_type = IndirectCountView;

	public:
		/** `count` is the maximum draw count over all sub-ranges. */
		IndirectBufferView commands;
		_::VkBuffer countBuffer;
		u64 countOffset;
		u32 drawCountLimit;

	public:
		[[nodiscard]] u32 subRanges() const noexcept;

		/** Assumes indirect usage of both buffers. */
		[[nodiscard]] static this_type forDrawIndexedCount(
			_::VkBuffer commands_,
			const u64 commandsSize_,
			const u64 offset_,
			const u32 maxDrawCount_,
			const u32 stride_,
			_::VkBuffer counts_,
			const u64 countsSize_,
			const u64 countOffset_,
			const u32 drawCountLimit_,
			const u32 deviceMaxDrawIndirectCount_
		);
	};
}

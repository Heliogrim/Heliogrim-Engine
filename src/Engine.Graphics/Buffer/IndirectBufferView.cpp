#include "IndirectBufferView.hpp"

#include "Buffer.hpp"
#include "../vkinc.hpp"

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	bool hasIndirectUsage(ref<const Buffer> buffer_) noexcept;

	void require(
		ptr<const char> what_,
		const IndirectViewError error_,
		const u64 bufferSize_,
		const u64 offset_,
		const u32 count_,
		const u32 stride_
	);
}

static_assert(IndirectBufferView::drawCommandSize == sizeof(vk::DrawIndirectCommand));
static_assert(IndirectBufferView::drawIndexedCommandSize == sizeof(vk::DrawIndexedIndirectCommand));

IndirectViewError hg::engine::graphics::checkIndirect(
	const u64 bufferSize_,
	const bool indirectUsage_,
	const u64 offset_,
	const u32 count_,
	const u32 stride_,
	const u32 commandSize_
) noexcept {

	if (not indirectUsage_) {
		return IndirectViewError::eMissingIndirectUsage;
	}

	if (offset_ % 4uLL != 0uLL) {
		return IndirectViewError::eMisalignedOffset;
	}

	if (count_ == 0uL) {
		return IndirectViewError::eNone;
	}

	if (count_ > 1uL) {
		if (stride_ % 4uL != 0uL) {
			return IndirectViewError::eMisalignedStride;
		}

		if (stride_ < commandSize_) {
			return IndirectViewError::eStrideTooSmall;
		}
	}

	if (offset_ > bufferSize_) {
		return IndirectViewError::eOutOfRange;
	}

	// stride * (count - 1) cannot overflow u64 (both fit u32), and the sum is compared against the remainder
	const auto span = (count_ > 1uL ? static_cast<u64>(stride_) * (count_ - 1uL) : 0uLL) + commandSize_;
	if (span > bufferSize_ - offset_) {
		return IndirectViewError::eOutOfRange;
	}

	return IndirectViewError::eNone;
}

ptr<const char> hg::engine::graphics::checkIndirectCount(
	const u64 commandsSize_,
	const u64 offset_,
	const u32 maxDrawCount_,
	const u32 stride_,
	const u64 countsSize_,
	const u64 countOffset_,
	const u32 drawCountLimit_,
	const u32 deviceMaxDrawIndirectCount_
) noexcept {

	constexpr auto size = IndirectBufferView::drawIndexedCommandSize;

	if (maxDrawCount_ == 0uL) {
		return "maxDrawCount is 0";
	}

	if (offset_ % 4uLL != 0uLL) {
		return "offset is not a multiple of 4 (VUID-vkCmdDrawIndexedIndirectCount-offset-02710)";
	}

	if (stride_ < size || stride_ % 4uL != 0uL) {
		return "stride is smaller than the command or not a multiple of 4 (VUID-vkCmdDrawIndexedIndirectCount-stride-03142)";
	}

	if (offset_ > commandsSize_ || static_cast<u64>(stride_) * (maxDrawCount_ - 1uL) + size > commandsSize_ - offset_) {
		return "arguments exceed the buffer (VUID-vkCmdDrawIndexedIndirectCount-maxDrawCount-03143)";
	}

	if (drawCountLimit_ == 0uL || drawCountLimit_ > deviceMaxDrawIndirectCount_) {
		return "drawCountLimit is 0 or above maxDrawIndirectCount";
	}

	if (countOffset_ % 4uLL != 0uLL) {
		return "count offset is not a multiple of 4 (VUID-vkCmdDrawIndexedIndirectCount-countBufferOffset-02716)";
	}

	const auto subRanges = static_cast<u64>(maxDrawCount_ / drawCountLimit_) + (maxDrawCount_ % drawCountLimit_ != 0uL ? 1uLL : 0uLL);
	if (countOffset_ > countsSize_ || 4uLL * subRanges > countsSize_ - countOffset_) {
		return "counts exceed the count buffer (VUID-vkCmdDrawIndexedIndirectCount-countBufferOffset-04129)";
	}

	return nullptr;
}

IndirectBufferView IndirectBufferView::forDraw(
	ref<const Buffer> buffer_,
	const u64 offset_,
	const u32 count_,
	const u32 stride_
) {
	const bool usage = hasIndirectUsage(buffer_);
	require(
		"IndirectBufferView::forDraw",
		checkIndirect(buffer_.size, usage, offset_, count_, stride_, drawCommandSize),
		buffer_.size,
		offset_,
		count_,
		stride_
	);
	return IndirectBufferView { buffer_.buffer, offset_, count_, stride_, drawCommandSize };
}

IndirectBufferView IndirectBufferView::forDrawIndexed(
	ref<const Buffer> buffer_,
	const u64 offset_,
	const u32 count_,
	const u32 stride_
) {
	const bool usage = hasIndirectUsage(buffer_);
	require(
		"IndirectBufferView::forDrawIndexed",
		checkIndirect(buffer_.size, usage, offset_, count_, stride_, drawIndexedCommandSize),
		buffer_.size,
		offset_,
		count_,
		stride_
	);
	return IndirectBufferView { buffer_.buffer, offset_, count_, stride_, drawIndexedCommandSize };
}

IndirectBufferView IndirectBufferView::forDrawIndexed(
	_::VkBuffer buffer_,
	const u64 bufferSize_,
	const u64 offset_,
	const u32 count_,
	const u32 stride_
) {
	require(
		"IndirectBufferView::forDrawIndexed",
		checkIndirect(bufferSize_, true, offset_, count_, stride_, drawIndexedCommandSize),
		bufferSize_,
		offset_,
		count_,
		stride_
	);
	return IndirectBufferView { buffer_, offset_, count_, stride_, drawIndexedCommandSize };
}

IndirectBufferView IndirectBufferView::forDispatch(_::VkBuffer buffer_, const u64 bufferSize_, const u64 offset_) {
	constexpr auto size = static_cast<u32>(sizeof(vk::DispatchIndirectCommand));
	require(
		"IndirectBufferView::forDispatch",
		checkIndirect(bufferSize_, true, offset_, 1uL, size, size),
		bufferSize_,
		offset_,
		1uL,
		size
	);
	return IndirectBufferView { buffer_, offset_, 1uL, size, size };
}

IndirectBufferView IndirectBufferView::forDispatch(ref<const Buffer> buffer_, const u64 offset_) {
	constexpr auto size = static_cast<u32>(sizeof(vk::DispatchIndirectCommand));
	const bool usage = hasIndirectUsage(buffer_);
	require(
		"IndirectBufferView::forDispatch",
		checkIndirect(buffer_.size, usage, offset_, 1uL, size, size),
		buffer_.size,
		offset_,
		1uL,
		size
	);
	return IndirectBufferView { buffer_.buffer, offset_, 1uL, size, size };
}

u32 IndirectCountView::subRanges() const noexcept {
	return commands.count / drawCountLimit + (commands.count % drawCountLimit != 0uL ? 1uL : 0uL);
}

IndirectCountView IndirectCountView::forDrawIndexedCount(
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
) {
	const auto* const rule = checkIndirectCount(
		commandsSize_, offset_, maxDrawCount_, stride_, countsSize_, countOffset_, drawCountLimit_, deviceMaxDrawIndirectCount_
	);
	if (rule != nullptr) {
		::hg::panic(
			std::string { "IndirectCountView::forDrawIndexedCount rejected: " } + rule + " [commandsSize " + std::to_string(commandsSize_) +
			", offset " + std::to_string(offset_) + ", maxDrawCount " + std::to_string(maxDrawCount_) + ", stride " +
			std::to_string(stride_) + ", countsSize " + std::to_string(countsSize_) + ", countOffset " + std::to_string(countOffset_) +
			", drawCountLimit " + std::to_string(drawCountLimit_) + "]"
		);
	}

	const auto commands = IndirectBufferView {
		commands_, offset_, maxDrawCount_, stride_, IndirectBufferView::drawIndexedCommandSize
	};
	return IndirectCountView { commands, counts_, countOffset_, drawCountLimit_ };
}

/**/

namespace {
	bool hasIndirectUsage(ref<const Buffer> buffer_) noexcept {
		return (buffer_.usageFlags.mask & static_cast<VkFlags>(vk::BufferUsageFlagBits::eIndirectBuffer)) != 0;
	}

	void require(
		ptr<const char> what_,
		const IndirectViewError error_,
		const u64 bufferSize_,
		const u64 offset_,
		const u32 count_,
		const u32 stride_
	) {
		if (error_ == IndirectViewError::eNone) {
			return;
		}

		constexpr static ptr<const char> rules[] {
			"none",
			"offset is not a multiple of 4 (VUID-vkCmdDispatchIndirect-offset-02710)",
			"stride is not a multiple of 4 (VUID-vkCmdDrawIndirect-drawCount-00476, VUID-vkCmdDrawIndexedIndirect-drawCount-00528)",
			"stride is smaller than the command (VUID-vkCmdDrawIndirect-drawCount-00476, VUID-vkCmdDrawIndexedIndirect-drawCount-00528)",
			"arguments exceed the buffer (VUID-vkCmdDispatchIndirect-offset-00407, VUID-vkCmdDrawIndirect-drawCount-00487/00488, "
			"VUID-vkCmdDrawIndexedIndirect-drawCount-00539/00540)",
			"buffer lacks indirect usage (VUID-vkCmdDispatchIndirect-buffer-02709)"
		};

		::hg::panic(
			std::string { what_ } + " rejected: " + rules[static_cast<u8>(error_)] + " [bufferSize " + std::to_string(bufferSize_) +
			", offset " + std::to_string(offset_) + ", count " + std::to_string(count_) + ", stride " + std::to_string(stride_) +
			"]"
		);
	}
}

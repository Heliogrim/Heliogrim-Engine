#pragma once

#include "Structs.hpp"
#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	/**
	 * One `vkCmdPipelineBarrier2`; resolved images and buffers, so the command bundle stays independent of the graph's
	 * `BarrierSet` (its views are handles). The executor performs that conversion.
	 */
	struct BarrierInfo {
		Vector<vk::ImageMemoryBarrier2> images;
		Vector<vk::BufferMemoryBarrier2> buffers;
	};

	/** Images, then buffers, live right behind the command (`allocateCommandExtra`). */
	class BarrierRCmd final :
		public RenderCommand {
	public:
		BarrierRCmd(const u32 imageCount_, const u32 bufferCount_) noexcept :
			imageCount(imageCount_),
			bufferCount(bufferCount_) {}

	public:
		u32 imageCount;
		u32 bufferCount;

		[[nodiscard]] ptr<vk::ImageMemoryBarrier2> imageData() noexcept {
			return reinterpret_cast<ptr<vk::ImageMemoryBarrier2>>(this + 1);
		}

		[[nodiscard]] ptr<vk::BufferMemoryBarrier2> bufferData() noexcept {
			return reinterpret_cast<ptr<vk::BufferMemoryBarrier2>>(imageData() + imageCount);
		}

		[[nodiscard]] std::span<const vk::ImageMemoryBarrier2> images() const noexcept {
			return { reinterpret_cast<ptr<const vk::ImageMemoryBarrier2>>(this + 1), imageCount };
		}

		[[nodiscard]] std::span<const vk::BufferMemoryBarrier2> buffers() const noexcept {
			return { reinterpret_cast<ptr<const vk::BufferMemoryBarrier2>>(images().data() + imageCount), bufferCount };
		}
	};

	static_assert(sizeof(BarrierRCmd) % alignof(vk::ImageMemoryBarrier2) == 0uz);
	static_assert(alignof(vk::ImageMemoryBarrier2) == alignof(vk::BufferMemoryBarrier2));
	static_assert(std::is_trivially_destructible_v<vk::ImageMemoryBarrier2> && std::is_trivially_copyable_v<vk::ImageMemoryBarrier2>);
	static_assert(std::is_trivially_destructible_v<vk::BufferMemoryBarrier2> && std::is_trivially_copyable_v<vk::BufferMemoryBarrier2>);
}

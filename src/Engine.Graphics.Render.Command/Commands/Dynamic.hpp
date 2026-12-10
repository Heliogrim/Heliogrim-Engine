#pragma once

#include "Structs.hpp"
#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::render::cmd {
	class DispatchRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchRCmd(const u32 x_, const u32 y_, const u32 z_) noexcept :
			x(x_),
			y(y_),
			z(z_) {}

	public:
		u32 x;
		u32 y;
		u32 z;
	};

	class DispatchIndirectRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchIndirectRCmd(ref<const graphics::IndirectBufferView> view_) noexcept :
			view(view_) {}

	public:
		graphics::IndirectBufferView view;
	};

	/** The `colorCount` colour attachments live right behind the command (`allocateCommandExtra`). */
	class BeginRenderingRCmd final :
		public RenderCommand {
	public:
		BeginRenderingRCmd(ref<const RenderingInfo> info_) noexcept :
			colorCount(static_cast<u32>(info_.colors.size())),
			depth(info_.depth),
			area(info_.area),
			layers(info_.layers),
			viewMask(info_.viewMask) {}

	public:
		u32 colorCount;
		Opt<RenderingAttachment> depth;
		vk::Rect2D area;
		u32 layers;
		u32 viewMask;

		[[nodiscard]] ptr<RenderingAttachment> data() noexcept {
			return reinterpret_cast<ptr<RenderingAttachment>>(this + 1);
		}

		[[nodiscard]] std::span<const RenderingAttachment> colors() const noexcept {
			return { reinterpret_cast<ptr<const RenderingAttachment>>(this + 1), colorCount };
		}
	};

	static_assert(sizeof(BeginRenderingRCmd) % alignof(RenderingAttachment) == 0uz);
	// the arena never runs destructors and the tail is written by copy
	static_assert(std::is_trivially_destructible_v<RenderingAttachment> && std::is_trivially_copyable_v<RenderingAttachment>);

	class EndRenderingRCmd final :
		public RenderCommand {
	public:
		constexpr EndRenderingRCmd() noexcept = default;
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

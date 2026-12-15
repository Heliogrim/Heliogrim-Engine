#pragma once

#include "Structs.hpp"
#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	struct RenderingAttachment {
		graph::ResourceView view;
		vk::ImageLayout layout;
		vk::AttachmentLoadOp load;
		vk::AttachmentStoreOp store;
		vk::ClearValue clear {};
	};

	/**
	 * The minimum for `vkCmdBeginRendering`; graph views resolved by the translator, no framebuffer.
	 * `colors` is read during the `beginRendering` call only: the command copies it.
	 */
	struct RenderingInfo {
		std::span<const RenderingAttachment> colors;
		Opt<RenderingAttachment> depth {};
		vk::Rect2D area;
		u32 layers = 1uL;
		/** Multiview: bit i renders view i; when non-zero, Vulkan ignores `layers`. */
		u32 viewMask = 0uL;
	};

	class RenderCommandAllocator;

	/** The `colorCount` colour attachments live right behind the command; only `make` sizes and fills them. */
	class BeginRenderingRCmd final :
		public RenderCommand {
	public:
		using this_type = BeginRenderingRCmd;

		/** Passkey: only `make` can name one, so the command never exists without its trailing storage. */
		class Key {
		private:
			friend BeginRenderingRCmd;

		private:
			constexpr Key() noexcept = default;
		};

	public:
		BeginRenderingRCmd(const Key, ref<const RenderingInfo> info_) noexcept :
			colorCount(static_cast<u32>(info_.colors.size())),
			depth(info_.depth),
			area(info_.area),
			layers(info_.layers),
			viewMask(info_.viewMask) {}

	public:
		BeginRenderingRCmd(cref<this_type>) = delete;

		BeginRenderingRCmd(mref<this_type>) = delete;

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	public:
		u32 colorCount;
		Opt<RenderingAttachment> depth;
		vk::Rect2D area;
		u32 layers;
		u32 viewMask;

	private:
		[[nodiscard]] ptr<RenderingAttachment> data() noexcept {
			return reinterpret_cast<ptr<RenderingAttachment>>(this + 1);
		}

	public:
		[[nodiscard]] std::span<const RenderingAttachment> colors() const noexcept {
			return { reinterpret_cast<ptr<const RenderingAttachment>>(this + 1), colorCount };
		}

	public:
		/** Allocates the command with room for `info_.colors` and copies them behind it. */
		[[nodiscard]] static ptr<this_type> make(ref<RenderCommandAllocator> alloc_, ref<const RenderingInfo> info_);
	};

	static_assert(sizeof(BeginRenderingRCmd) % alignof(RenderingAttachment) == 0uz);
	// the arena never runs destructors and the tail is written by copy
	static_assert(std::is_trivially_destructible_v<RenderingAttachment> && std::is_trivially_copyable_v<RenderingAttachment>);
}

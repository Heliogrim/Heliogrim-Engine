#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Types;
import std;
#endif

namespace hg::engine::render::cmd {
	class RenderCommandAllocator;

	/** Same trailing storage as `BindUniformDataRCmd`; only `make` sizes and fills it. */
	class PushConstantsRCmd final :
		public RenderCommand {
	public:
		using this_type = PushConstantsRCmd;

		/** Passkey: only `make` can name one, so the command never exists without its trailing storage. */
		class Key {
		private:
			friend PushConstantsRCmd;

		private:
			constexpr Key() noexcept = default;
		};

	public:
		PushConstantsRCmd(const Key, const u32 offset_, const u32 size_) noexcept :
			offset(offset_),
			size(size_) {}

	public:
		PushConstantsRCmd(cref<this_type>) = delete;

		PushConstantsRCmd(mref<this_type>) = delete;

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	public:
		u32 offset;
		u32 size;

	private:
		[[nodiscard]] ptr<std::byte> data() noexcept {
			return reinterpret_cast<ptr<std::byte>>(this + 1);
		}

	public:
		[[nodiscard]] std::span<const std::byte> bytes() const noexcept {
			return { reinterpret_cast<ptr<const std::byte>>(this + 1), size };
		}

	public:
		/** Allocates the command with room for `data_` and copies it behind it. */
		[[nodiscard]] static ptr<this_type> make(ref<RenderCommandAllocator> alloc_, const u32 offset_, const std::span<const std::byte> data_);
	};
}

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

	/** Serves uniform and storage elements (`RenderCommandBuffer::bindData`). The `size` bytes live right behind the command; only `make` sizes and fills them. */
	class BindUniformDataRCmd final :
		public RenderCommand {
	public:
		using this_type = BindUniformDataRCmd;

		/** Passkey: only `make` can name one, so the command never exists without its trailing storage. */
		class Key {
		private:
			friend BindUniformDataRCmd;

		private:
			constexpr Key() noexcept = default;
		};

	public:
		constexpr static u32 maxSize = 4096u;

	public:
		BindUniformDataRCmd(const Key, const StringView id_, const u32 size_) noexcept :
			id(id_),
			size(size_) {}

	public:
		BindUniformDataRCmd(cref<this_type>) = delete;

		BindUniformDataRCmd(mref<this_type>) = delete;

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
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
		[[nodiscard]] static ptr<this_type> make(ref<RenderCommandAllocator> alloc_, const StringView id_, const std::span<const std::byte> data_);
	};
}

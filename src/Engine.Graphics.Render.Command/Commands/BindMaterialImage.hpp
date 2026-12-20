#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import std;
#endif

namespace hg::engine::render::cmd {
	/**
	 * Binds externally owned sampled image views (raw native handles, one per array element) under the interface id.
	 * The `count` views live right behind the command; only `RenderCommandBuffer::bindMaterialImages` sizes and fills them.
	 *
	 * shortcut: the owner of the view is outside the graph and nothing tracks its layout (shader-read assumed); W16.1 replaces this with resource-table entries.
	 */
	class BindMaterialImageRCmd final :
		public RenderCommand {
	public:
		BindMaterialImageRCmd(const StringView id_, const u32 count_) noexcept :
			id(id_),
			count(count_) {}

		BindMaterialImageRCmd(ref<const BindMaterialImageRCmd>) = delete;

		BindMaterialImageRCmd(mref<BindMaterialImageRCmd>) = delete;

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
		u32 count;

	public:
		[[nodiscard]] ptr<u64> data() noexcept {
			return reinterpret_cast<ptr<u64>>(this + 1);
		}

		[[nodiscard]] std::span<const u64> views() const noexcept {
			return { reinterpret_cast<ptr<const u64>>(this + 1), count };
		}
	};

	static_assert(sizeof(BindMaterialImageRCmd) % alignof(u64) == 0uz);
}

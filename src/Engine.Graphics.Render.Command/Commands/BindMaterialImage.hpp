#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import std;
#endif

namespace hg::engine::render::cmd {
	/**
	 * Binds an externally owned sampled image view (raw native handle) under the interface id.
	 *
	 * shortcut: the owner of the view is outside the graph and nothing tracks its layout (shader-read assumed); W16.1 replaces this with resource-table entries.
	 */
	class BindMaterialImageRCmd final :
		public RenderCommand {
	public:
		BindMaterialImageRCmd(const StringView id_, const u64 nativeView_) noexcept :
			id(id_),
			nativeView(nativeView_) {}

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
		u64 nativeView;
	};
}

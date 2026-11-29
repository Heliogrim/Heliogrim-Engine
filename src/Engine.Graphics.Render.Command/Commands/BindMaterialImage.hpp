#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import std;
#endif

namespace hg::engine::render::cmd {
	/**
	 * Binds an externally owned sampled image view (raw native handle) under the symbol.
	 *
	 * shortcut: the owner of the view is outside the graph and nothing tracks its layout (shader-read assumed); W16.1 replaces this with resource-table entries.
	 */
	class BindMaterialImageRCmd final :
		public RenderCommand {
	public:
		BindMaterialImageRCmd(const accel::lang::SymbolId symbolId_, const u64 nativeView_) noexcept :
			symbolId(symbolId_),
			nativeView(nativeView_) {}

		accel::lang::SymbolId symbolId;
		u64 nativeView;
	};
}

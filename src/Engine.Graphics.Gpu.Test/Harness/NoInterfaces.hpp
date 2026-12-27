#pragma once

#include "ExecutorGpu.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::test::gpu {
	class NoInterfaces final :
		public rg::InterfaceSource {
	public:
		Result<Vector<engine::accel::lang::ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(
			rg::EffectRef,
			ref<const rg::Specialisation>
		) override {
			return Expected<Vector<engine::accel::lang::ir::InterfaceDesc>> { Vector<engine::accel::lang::ir::InterfaceDesc> {} };
		}

		Vector<String> materialBindingIds(rg::EffectRef) override {
			return {};
		}
	};
}

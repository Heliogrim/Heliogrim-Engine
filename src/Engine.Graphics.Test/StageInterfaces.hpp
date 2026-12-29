#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::test {
	/** The interfaces of the authored stages, as the renderer's pipeline source derives them. */
	class StageInterfaces final :
		public engine::render::graph::InterfaceSource {
	public:
		Result<Vector<engine::accel::lang::ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(
			engine::render::graph::EffectRef effect_,
			ref<const engine::render::graph::Specialisation>
		) override {
			auto interfaces = Vector<engine::accel::lang::ir::InterfaceDesc> {};
			for (const auto& stage : effect_->getStages()) {
				interfaces.push_back(engine::accel::lang::ir::describeInterface(*stage->getIntermediate()->ir));
			}

			return Expected<Vector<engine::accel::lang::ir::InterfaceDesc>> { std::move(interfaces) };
		}

		Vector<String> materialBindingIds(engine::render::graph::EffectRef) override {
			return {};
		}
	};
}

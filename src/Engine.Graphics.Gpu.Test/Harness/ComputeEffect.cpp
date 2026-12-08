#include "ComputeEffect.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import std;

using namespace hg::engine;
using namespace hg;

hg::engine::render::graph::EffectRef hg::test::gpu::makeComputeEffect(const StringView name_, const StringView source_) {
	using namespace accel::lang;

	const auto none = [](const StringView) -> Opt<String> { return None; };
	auto parsed = ir::parseModule(name_, source_, ir::EntryKind::eCompute, ir::ModuleResolver { none });
	if (not parsed.has_value()) {
		return {};
	}

	auto intermediate = make_smr<Intermediate>();
	intermediate->ir = make_smr<const ir::Module>(new ir::Module { std::move(parsed).value() });

	auto& scope = intermediate->rep.globalScope;
	for (auto& entry : ir::computeInterface(*intermediate->ir)) {
		if (entry.implicit) {
			continue;
		}

		auto var = make_uptr<Variable>();
		var->annotation = make_uptr<SymbolIdAnnotation>(std::move(entry.id));
		(entry.input ? scope.inbound : scope.outbound).push_back(std::move(var));
	}

	auto stage = make_smr<accel::Stage>(accel::StageFlagBits::eCompute);
	stage->setIntermediate(std::move(intermediate));

	auto guid = Guid {};
	GuidGenerate(guid);
	return make_smr<const accel::AccelerationEffect>(
		new accel::AccelerationEffect { std::move(guid), String { name_ }, Vector<smr<accel::Stage>> { std::move(stage) } }
	);
}

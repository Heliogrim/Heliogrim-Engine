#include "ComputeEffect.hpp"
#include "ParseStage.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import std;

using namespace hg::engine;
using namespace hg;
using namespace hg::test::gpu;

hg::engine::render::graph::EffectRef hg::test::gpu::makeComputeEffect(const StringView name_, const StringView source_) {
	using namespace accel::lang;

	auto parsed = parseStage(name_, source_, ir::EntryKind::eCompute);
	if (parsed.intermediate == nullptr) {
		return {};
	}

	auto stage = make_smr<accel::Stage>(accel::StageFlagBits::eCompute);
	stage->setIntermediate(std::move(parsed.intermediate));

	auto guid = Guid {};
	GuidGenerate(guid);
	return make_smr<const accel::AccelerationEffect>(
		new accel::AccelerationEffect { std::move(guid), String { name_ }, Vector<smr<accel::Stage>> { std::move(stage) } }
	);
}

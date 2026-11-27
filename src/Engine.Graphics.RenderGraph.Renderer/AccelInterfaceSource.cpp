#include "AccelInterfaceSource.hpp"

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> AccelInterfaceSource::interfacesOf(
	EffectRef effect_,
	ref<const Specialisation>
) {
	// authored stages carry their module but no interface (only a lowering fills it), so derive it from the module
	auto interfaces = accel::describeInterfaces(*effect_);
	const auto& stages = effect_->getStages();
	for (auto index = 0uz; index < stages.size() && index < interfaces.size(); ++index) {
		const auto intermediate = stages[index]->getIntermediate();
		if (intermediate != nullptr && intermediate->ir != nullptr && intermediate->interface.entries.empty()) {
			interfaces[index] = accel::lang::ir::describeInterface(*intermediate->ir);
		}
	}
	return Expected<Vector<accel::lang::ir::InterfaceDesc>> { std::move(interfaces) };
}

Vector<String> AccelInterfaceSource::materialBindingIds(EffectRef) {
	// shortcut: no material system yet, so no binding is material provided; wire it with the materials.
	return {};
}

bool AccelInterfaceSource::ready(EffectRef effect_, ref<const Specialisation> specialisation_) {
	concurrent::SpinLock guard { _lock };
	return std::ranges::any_of(
		_ready,
		[&](const Entry& entry_) { return entry_.effect == effect_.get() && entry_.features == specialisation_.features; }
	);
}

void AccelInterfaceSource::prepare(EffectRef effect_, ref<const Specialisation> specialisation_) {
	concurrent::SpinLock guard { _lock };
	if (std::ranges::any_of(
		_ready,
		[&](const Entry& entry_) { return entry_.effect == effect_.get() && entry_.features == specialisation_.features; }
	)) {
		return;
	}
	_ready.push_back(Entry { effect_.get(), specialisation_.features });
}

nmpt<const accel::AccelerationPipeline> AccelInterfaceSource::pipeline(EffectRef effect_, ref<const Specialisation> specialisation_) {
	concurrent::SpinLock guard { _lock };
	const auto found = std::ranges::find_if(
		_ready,
		[&](const Entry& entry_) { return entry_.effect == effect_.get() && entry_.features == specialisation_.features; }
	);
	return found != _ready.end() ? found->pipeline.get() : nullptr;
}

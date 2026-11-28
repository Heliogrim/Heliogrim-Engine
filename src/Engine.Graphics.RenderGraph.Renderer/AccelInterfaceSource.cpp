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

PipelineHandle AccelInterfaceSource::prepare(ref<const PassPipelineDesc> desc_, Urgency) {
	concurrent::SpinLock guard { _lock };
	const auto found = std::ranges::find_if(
		_entries,
		[&](const Entry& entry_) {
			return entry_.effect == desc_.effect.get() && entry_.features == desc_.specialisation.features && entry_.state == desc_.state;
		}
	);
	if (found != _entries.end()) {
		return PipelineHandle { static_cast<u32>(found - _entries.begin()) };
	}
	_entries.push_back(Entry { desc_.effect.get(), desc_.specialisation.features, desc_.state });
	return PipelineHandle { static_cast<u32>(_entries.size() - 1uz) };
}

u64 AccelInterfaceSource::driverCreates() const noexcept {
	// shortcut: no pipeline is created here yet, so 0; the pipeline cache reports real driver creates
	return 0uLL;
}

nmpt<const accel::AccelerationPipeline> AccelInterfaceSource::resolve(PipelineHandle handle_) const noexcept {
	concurrent::SpinLock guard { _lock };
	return handle_.index < _entries.size() ? _entries[handle_.index].pipeline.get() : nullptr;
}

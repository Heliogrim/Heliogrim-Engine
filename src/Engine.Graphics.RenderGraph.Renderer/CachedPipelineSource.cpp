#include "CachedPipelineSource.hpp"

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

CachedPipelineSource::CachedPipelineSource(ref<accel::PipelineCache> cache_) :
	_cache(cache_) {}

Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> CachedPipelineSource::interfacesOf(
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

Vector<String> CachedPipelineSource::materialBindingIds(EffectRef) {
	// shortcut: no material system yet, so no binding is material provided; wire it with the materials.
	return {};
}

PipelineHandle CachedPipelineSource::prepare(ref<const PassPipelineDesc> desc_, const Urgency urgency_) {
	return _cache.request(desc_, urgency_);
}

u64 CachedPipelineSource::driverCreates() const noexcept {
	return _cache.driverCreates();
}

u32 CachedPipelineSource::inflight() const noexcept {
	return _cache.inflight();
}

nmpt<const accel::AccelerationPipeline> CachedPipelineSource::resolve(const PipelineHandle handle_) const noexcept {
	return _cache.resolve(handle_);
}

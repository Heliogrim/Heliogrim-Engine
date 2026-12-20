#include "CompiledGraph.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

u64 GraphKeyHash::operator()(ref<const GraphKey> key_) const noexcept {
	auto seed = key_.shape;
	for (const auto part : { key_.features, key_.settings }) {
		hash::hash_combine(seed, part);
	}

	return seed;
}

u64 hg::engine::render::graph::hashOf(ref<const FeatureSet> features_) {
	auto names = features_ | std::views::transform(&FeatureId::name) | std::ranges::to<Vector<StringView>>();
	std::ranges::sort(names);
	const auto [first, last] = std::ranges::unique(names);
	names.erase(first, last);

	auto seed = static_cast<u64>(names.size());
	for (const auto name : names) {
		hash::hash_combine(seed, std::hash<StringView> {}(name));
	}

	return seed;
}

CompiledGraph::CompiledGraph(
	GraphKey key_,
	ExpandedGraph graph_,
	Vector<PassHandle> passes_,
	Lifetimes lifetimes_,
	FrameBarriers barriers_,
	Vector<SwitchRange> switchTables_,
	Vector<accel::FixedState> passStates_,
	Vector<engine::diag::Diagnostic> warnings_,
	Vector<Vector<AttachmentOps>> attachments_,
	Vector<CompiledReadback> readbacks_
) :
	_key(key_),
	_graph(std::move(graph_)),
	_passes(std::move(passes_)),
	_lifetimes(std::move(lifetimes_)),
	_barriers(std::move(barriers_)),
	_switchTables(std::move(switchTables_)),
	_passStates(std::move(passStates_)),
	_warnings(std::move(warnings_)),
	_attachments(std::move(attachments_)),
	_readbacks(std::move(readbacks_)) {
	_passSites.reserve(_passes.size());
	for (const auto& pass : _passes) {
		_passSites.push_back(&obs::registerSite(std::string_view { _graph.declaration.passes[pass.index].name }));
	}
}

CompiledGraph::~CompiledGraph() = default;

ref<const GraphKey> CompiledGraph::key() const noexcept {
	return _key;
}

ref<const ExpandedGraph> CompiledGraph::graph() const noexcept {
	return _graph;
}

ref<const Vector<PassHandle>> CompiledGraph::passes() const noexcept {
	return _passes;
}

ref<const Lifetimes> CompiledGraph::lifetimes() const noexcept {
	return _lifetimes;
}

ref<const FrameBarriers> CompiledGraph::barriers() const noexcept {
	return _barriers;
}

ref<const Vector<SwitchRange>> CompiledGraph::switchTables() const noexcept {
	return _switchTables;
}

ref<const Vector<engine::accel::FixedState>> CompiledGraph::passStates() const noexcept {
	return _passStates;
}

ref<const Vector<engine::diag::Diagnostic>> CompiledGraph::warnings() const noexcept {
	return _warnings;
}

ref<const Vector<Vector<AttachmentOps>>> CompiledGraph::attachments() const noexcept {
	return _attachments;
}

ref<const Vector<DeclaredHostTask>> CompiledGraph::hostTasks() const noexcept {
	return _graph.declaration.hostTasks;
}

ref<const Vector<CompiledReadback>> CompiledGraph::readbacks() const noexcept {
	return _readbacks;
}

ref<const Vector<ptr<const obs::SpanSite>>> CompiledGraph::passSites() const noexcept {
	return _passSites;
}

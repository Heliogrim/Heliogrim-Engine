module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

NodeId Graph::add(const NodeKind kind_) {
	auto node = Node { .kind = kind_, .bypassable = false, .parameters = {} };
	for (const auto& info : nodeInfo(kind_).parameters) {
		node.parameters.push_back({ .value = info.initial });
	}

	_nodes.push_back(std::move(node));
	return { static_cast<u32>(_nodes.size() - 1u) };
}

void Graph::set(const NodeId id_, const u32 parameter_, const Parameter value_) {
	if (not holds(id_)) {
		return;
	}

	auto& node = _nodes[id_.value];
	assertrt(parameter_ < node.parameters.size());

	const auto& info = nodeInfo(node.kind).parameters[parameter_];
	node.parameters[parameter_] = { .value = sanitize(info, value_.value), .mode = value_.mode };
}

void Graph::setBypassable(const NodeId id_, const bool bypassable_) {
	if (holds(id_)) {
		_nodes[id_.value].bypassable = bypassable_;
	}
}

void Graph::connect(const NodeId from_, const NodeId to_) {
	// Both are checked, a dangling edge never reaches the compiler
	const auto holdsFrom = holds(from_);
	if (holds(to_) && holdsFrom) {
		_edges.push_back({ .from = from_, .to = to_ });
	}
}

std::span<const Graph::Node> Graph::nodes() const noexcept {
	return _nodes;
}

std::span<const Graph::Edge> Graph::edges() const noexcept {
	return _edges;
}

bool Graph::hasUnknownNode() const noexcept {
	return _hasUnknownNode;
}

bool Graph::holds(const NodeId id_) noexcept {
	const auto held = id_.value < _nodes.size();
	_hasUnknownNode |= not held;
	return held;
}

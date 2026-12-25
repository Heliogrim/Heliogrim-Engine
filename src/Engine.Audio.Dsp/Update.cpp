module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

NodeUpdate::NodeUpdate(ref<const FinalizedGraph> graph_, const NodeId node_, std::span<const f32> values_) :
	_compiled(graph_._compiled),
	_format(graph_.format()),
	_node(node_) {
	const auto found = findNode(graph_.compiled(), node_);
	if (found == nullptr) {
		return;
	}

	const auto& slot = graph_.slots()[static_cast<std::size_t>(found - graph_.compiled().nodes().data())];
	const auto& info = nodeInfo(found->kind);
	const auto initial = graph_.parameters().subspan(slot.parameters, found->parameters.size());
	_values.assign(initial.begin(), initial.end());
	std::ranges::copy(values_.first(std::min(values_.size(), _values.size())), _values.begin());

	const auto constantBytes = info.constantBytes(_format);
	_constants.resize((constantBytes + FinalizedGraph::alignment - 1uz) / FinalizedGraph::alignment);
	info.finalize(_format, _values, std::as_writable_bytes(std::span { _constants }).first(constantBytes), graph_.transforms());
}

NodeUpdate hg::engine::audio::dsp::prepare(ref<const FinalizedGraph> graph_, const NodeId node_, std::span<const f32> values_) {
	return NodeUpdate { graph_, node_, values_ };
}

void hg::engine::audio::dsp::apply(ref<const FinalizedGraph> graph_, ref<VoiceState> voice_, ref<const NodeUpdate> update_) noexcept {
	::hg::assertrt(voice_.builtFor(graph_));
	::hg::assertrt(update_._compiled.get() == &graph_.compiled() && update_._format == graph_.format());

	const auto found = findNode(graph_.compiled(), update_._node);
	if (found == nullptr) {
		return;
	}

	const auto index = static_cast<std::size_t>(found - graph_.compiled().nodes().data());
	const auto& slot = graph_.slots()[index];
	const auto constants = std::as_bytes(std::span { update_._constants }).first(nodeInfo(found->kind).constantBytes(update_._format));
	std::ranges::copy(update_._values, voice_._parameters.subspan(slot.parameters).begin());
	std::ranges::copy(constants, voice_._constants.subspan(slot.constants).begin());
	++voice_._generations[index];
}

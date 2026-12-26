module;

module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Audio.Dsp;
import Engine.Common;
import Engine.Memory;
import Engine.Observability;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace {
	constinit auto batchesDeferredMetric = engine::obs::Counter<u64> { "audio.batches_deferred" };
	constinit auto blockWorstMetric = engine::obs::Gauge<u64> { "audio.block_ns_worst" };
	constinit auto latencyMetric = engine::obs::Gauge<s64> { "audio.latency_ns" };
}

Playback::Playback(
	ref<memory::PagePool> pool_,
	ref<CommandQueues> queues_,
	ref<const AudioConfig>,
	ref<const dsp::BlockFormat> format_,
	ref<const PlaybackLimits> limits_
) :
	_pool(pool_),
	_queues(queues_),
	_limits(limits_),
	_mtx(),
	_format(format_),
	_lastId(0u),
	_voiceCount(0u),
	_instances(),
	_stops(),
	_oldestCommandAt(),
	_publishing(),
	_free(),
	_stats() {
	_instances.reserve(limits_.voices);
	_stops.reserve(limits_.voices);

	_free.reserve(limits_.batches);
	for (auto i = 0u; i < limits_.batches; ++i) {
		auto batch = make_uptr<CommandBatch>();
		batch->plays.reserve(limits_.voices);
		batch->changes.reserve(limits_.voices);
		batch->stops.reserve(limits_.voices);
		_free.push_back(std::move(batch));
	}
}

InstanceId Playback::play(sptr<const dsp::CompiledGraph> graph_) {
	const auto calledAt = AudioClock::now();
	const auto reserved = withLock(
		_mtx,
		[&] {
			if (_voiceCount == _limits.voices) {
				return false;
			}

			++_voiceCount;
			return true;
		}
	);

	if (not reserved) {
		return {};
	}

	auto graph = make_sptr<const dsp::FinalizedGraph>(dsp::finalize(_pool, graph_, _format));
	auto voice = make_uptr<Voice>(InstanceId {}, graph, dsp::VoiceState { _pool, *graph }, 0.);

	return withLock(
		_mtx,
		[&] {
			::hg::assertrt(graph->format() == _format);

			const auto id = InstanceId { ++_lastId };
			voice->id = id;
			_instances.push_back(
				{ .id = id, .compiled = std::move(graph_), .graph = std::move(graph), .staged = std::move(voice), .values = {} }
			);
			note(calledAt);
			return id;
		}
	);
}

void Playback::stop(const InstanceId id_) {
	const auto calledAt = AudioClock::now();

	// Released after the lock
	auto removed = Instance {};
	withLock(
		_mtx,
		[&] {
			const auto instance = std::ranges::find(_instances, id_, &Instance::id);
			if (instance == _instances.end()) {
				return;
			}

			removed = std::move(*instance);
			_instances.erase(instance);
			--_voiceCount;

			if (not removed.staged) {
				_stops.push_back(id_);
				note(calledAt);

			} else if (not hasStaged()) {
				_oldestCommandAt = {};
			}
		}
	);
}

void Playback::setParameter(const InstanceId id_, const dsp::NodeId node_, const u32 parameter_, const f32 value_) {
	const auto calledAt = AudioClock::now();
	withLock(
		_mtx,
		[&] {
			const auto instance = std::ranges::find(_instances, id_, &Instance::id);
			if (instance == _instances.end() || node_ == dsp::noNode) {
				return;
			}

			const auto nodes = instance->compiled->nodes();
			const auto node = std::ranges::find(nodes, node_, &dsp::CompiledGraph::Node::source);
			if (node == nodes.end() || parameter_ >= node->parameters.size()) {
				return;
			}

			::hg::assertrt(not dsp::nodeInfo(node->kind).prepared);

			if (instance->staged) {
				dsp::setParameter(*instance->graph, instance->staged->state, node_, parameter_, value_);
			}

			const auto value = std::ranges::find_if(
				instance->values,
				[&](ref<const Value> entry_) { return entry_.node == node_ && entry_.parameter == parameter_; }
			);
			const auto changed = Value { .node = node_, .parameter = parameter_, .value = value_, .dirty = not instance->staged };
			if (value == instance->values.end()) {
				instance->values.push_back(changed);

			} else {
				*value = changed;
			}
			note(calledAt);
		}
	);
}

void Playback::publish() {
	const auto running = _publishing.test_and_set(std::memory_order_acquire);
	::hg::assertrt(not running);

	collect();
	send();

	_publishing.clear(std::memory_order_release);
}

PlaybackStats Playback::stats() const {
	return _stats;
}

void Playback::note(const AudioClock::time_point calledAt_) {
	if (_oldestCommandAt == AudioClock::time_point {} || calledAt_ < _oldestCommandAt) {
		_oldestCommandAt = calledAt_;
	}
}

bool Playback::hasStaged() const {
	return not _stops.empty() || std::ranges::any_of(
		_instances,
		[](ref<const Instance> instance_) {
			return instance_.staged != nullptr || std::ranges::any_of(instance_.values, &Value::dirty);
		}
	);
}

void Playback::collect() {
	_stats.timings = {};
	auto sampled = false;

	for (auto batch = uptr<CommandBatch> {}; _queues.returns.try_pop(batch);) {
		for (auto i = 0u; i < batch->timings.count; ++i) {
			_stats.timings.add(batch->timings.nanoseconds[i]);
		}

		if (batch->oldestCommandAt != AudioClock::time_point {} && batch->outputAt != AudioClock::time_point {}) {
			_stats.callToOutput = batch->outputAt - batch->oldestCommandAt;
			_stats.sealToOutput = batch->outputAt - batch->sealedAt;
			++_stats.latencySamples;
			sampled = true;
		}

		// Resets every field, keeps the capacity of the vectors and frees the retired voices here
		auto plays = std::move(batch->plays);
		auto changes = std::move(batch->changes);
		auto stops = std::move(batch->stops);
		*batch = CommandBatch {};
		plays.clear();
		changes.clear();
		stops.clear();
		batch->plays = std::move(plays);
		batch->changes = std::move(changes);
		batch->stops = std::move(stops);

		_free.push_back(std::move(batch));
	}

	const auto timings = std::span { _stats.timings.nanoseconds }.first(_stats.timings.count);
	if (not timings.empty()) {
		blockWorstMetric.set(std::ranges::max(timings));
	}
	if (sampled) {
		latencyMetric.set(_stats.callToOutput.count());
	}
}

void Playback::send() {
	if (_free.empty()) {
		if (withLock(_mtx, [&] { return hasStaged(); })) {
			++_stats.batchesDeferred;
			batchesDeferredMetric.add(1u);
		}

		return;
	}

	// An empty batch would only take one away from the next commands while one already waits for the device
	if (_free.size() < _limits.batches && not withLock(_mtx, [&] { return hasStaged(); })) {
		return;
	}

	auto batch = std::move(_free.back());
	_free.pop_back();

	withLock(
		_mtx,
		[&] {
			for (auto& instance : _instances) {
				if (instance.staged) {
					batch->plays.push_back(std::move(instance.staged));
				}

				for (auto& value : instance.values) {
					if (value.dirty) {
						batch->changes.push_back(
							{ .id = instance.id, .node = value.node, .parameter = value.parameter, .value = value.value }
						);
						value.dirty = false;
					}
				}
			}

			for (const auto id : _stops) {
				batch->stops.push_back({ .id = id, .retired = {} });
			}
			_stops.clear();

			batch->oldestCommandAt = std::exchange(_oldestCommandAt, {});
		}
	);

	batch->sealedAt = AudioClock::now();
	const auto pushed = _queues.commands.try_push(std::move(batch));
	::hg::assertrt(pushed);
}

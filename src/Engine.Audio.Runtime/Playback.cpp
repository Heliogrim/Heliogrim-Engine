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
	ref<const AudioConfig> config_,
	ref<const dsp::BlockFormat> format_,
	ref<const PlaybackLimits> limits_
) :
	_pool(pool_),
	_queues(queues_),
	_config(config_),
	_limits(limits_),
	_channels(format_.channels),
	_wishedRate(format_.sampleRate),
	_mtx(),
	_format(format_),
	_formatStaged(false),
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
		batch->curves.reserve(limits_.voices);
		batch->replaces.reserve(limits_.voices);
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

	// Built without the lock, again when the format changed meanwhile
	while (true) {
		const auto format = withLock(_mtx, [&] { return _format; });
		auto graph = make_sptr<const dsp::FinalizedGraph>(dsp::finalize(_pool, graph_, format));
		auto voice = make_uptr<Voice>(InstanceId {}, graph, dsp::VoiceState { _pool, *graph }, 0.);

		const auto played = withLock(
			_mtx,
			[&] {
				if (graph->format() != _format) {
					return InstanceId {};
				}

				const auto id = InstanceId { ++_lastId };
				voice->id = id;
				_instances.push_back(
					{
						.id = id,
						.compiled = std::move(graph_),
						.graph = std::move(graph),
						.staged = std::move(voice),
						.values = {},
						.curves = {},
						.sent = false
					}
				);
				note(calledAt);
				return id;
			}
		);

		if (played != InstanceId {}) {
			return played;
		}
	}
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

			if (removed.sent) {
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

void Playback::setParameters(const InstanceId id_, const dsp::NodeId node_, const std::span<const f32> values_) {
	const auto calledAt = AudioClock::now();
	if (node_ == dsp::noNode) {
		return;
	}

	for (auto done = false; not done;) {
		auto compiled = sptr<const dsp::CompiledGraph> {};
		auto graph = sptr<const dsp::FinalizedGraph> {};
		auto format = dsp::BlockFormat {};
		withLock(
			_mtx,
			[&] {
				const auto instance = std::ranges::find(_instances, id_, &Instance::id);
				if (instance == _instances.end()) {
					return;
				}

				const auto nodes = instance->compiled->nodes();
				const auto node = std::ranges::find(nodes, node_, &dsp::CompiledGraph::Node::source);
				if (node == nodes.end()) {
					return;
				}

				::hg::assertrt(dsp::nodeInfo(node->kind).prepared);

				compiled = instance->compiled;
				graph = instance->graph;
				format = _format;
			}
		);

		if (not compiled) {
			return;
		}

		// A rebuild is under way and the record has no graph of the new format yet
		if (not graph) {
			graph = make_sptr<const dsp::FinalizedGraph>(dsp::finalize(_pool, compiled, format));
		}

		// Both hold what they replace after the lock
		auto values = Vector<f32>(values_.begin(), values_.end());
		auto update = Opt<dsp::NodeUpdate> { dsp::prepare(*graph, node_, values_) };

		done = withLock(
			_mtx,
			[&] {
				const auto instance = std::ranges::find(_instances, id_, &Instance::id);
				if (instance == _instances.end()) {
					return true;
				}

				if (graph->format() != _format) {
					return false;
				}

				auto curve = std::ranges::find(instance->curves, node_, &Curve::node);
				if (curve == instance->curves.end()) {
					instance->curves.push_back({ .node = node_, .values = {}, .update = {} });
					curve = instance->curves.end() - 1;
				}
				std::swap(curve->values, values);

				if (instance->staged) {
					dsp::apply(*instance->graph, instance->staged->state, *update);

				} else {
					curve->update.swap(update);
				}
				note(calledAt);
				return true;
			}
		);
	}
}

bool Playback::requestRate(const u32 sampleRate_) noexcept {
	if (not dsp::isValid(_config.format(sampleRate_, _channels))) {
		return false;
	}

	_wishedRate.store(sampleRate_, std::memory_order_relaxed);
	return true;
}

void Playback::rebuildForDevice() {
	if (auto rebuild = beginRebuild()) {
		build(*rebuild);
		attach(std::move(*rebuild));
	}
}

Opt<Playback::Rebuild> Playback::beginRebuild() {
	const auto sampleRate = _wishedRate.load(std::memory_order_relaxed);
	auto rebuild = Opt<Rebuild> {};

	// Of the old format, released after the lock
	auto graphs = Vector<sptr<const dsp::FinalizedGraph>> {};
	auto voices = Vector<uptr<Voice>> {};
	auto updates = Vector<Opt<dsp::NodeUpdate>> {};

	withLock(
		_mtx,
		[&] {
			if (sampleRate == _format.sampleRate) {
				return;
			}

			_format = _config.format(sampleRate, _channels);
			rebuild = Rebuild { .format = _format, .instances = {} };
			// Already here, so that `stop` sees something waiting until `attach`
			_formatStaged = true;

			for (auto& instance : _instances) {
				graphs.push_back(std::move(instance.graph));
				voices.push_back(std::move(instance.staged));

				auto curves = Vector<Curve> {};
				for (auto& curve : instance.curves) {
					updates.push_back(std::exchange(curve.update, None));
					curves.push_back({ .node = curve.node, .values = curve.values, .update = {} });
				}
				rebuild->instances.push_back(
					{ .id = instance.id, .compiled = instance.compiled, .curves = std::move(curves), .voice = {} }
				);
			}
		}
	);
	return rebuild;
}

void Playback::build(ref<Rebuild> rebuild_) const {
	for (auto& entry : rebuild_.instances) {
		const auto graph = make_sptr<const dsp::FinalizedGraph>(dsp::finalize(_pool, entry.compiled, rebuild_.format));
		entry.voice = make_uptr<Voice>(entry.id, graph, dsp::VoiceState { _pool, *graph }, 0.);

		for (const auto& curve : entry.curves) {
			dsp::apply(*graph, entry.voice->state, dsp::prepare(*graph, curve.node, curve.values));
		}
	}
}

void Playback::attach(mref<Rebuild> rebuild_) {
	// Released after the lock
	auto updates = Vector<Opt<dsp::NodeUpdate>> {};

	withLock(
		_mtx,
		[&] {
			for (auto& entry : rebuild_.instances) {
				const auto instance = std::ranges::find(_instances, entry.id, &Instance::id);
				if (instance == _instances.end()) {
					continue;
				}

				// Edits since `beginRebuild` are only in the record
				auto& voice = *entry.voice;
				for (auto& value : instance->values) {
					dsp::setParameter(*voice.graph, voice.state, value.node, value.parameter, value.value);
					value.dirty = false;
				}
				for (auto& curve : instance->curves) {
					if (curve.update) {
						dsp::apply(*voice.graph, voice.state, *curve.update);
						updates.push_back(std::exchange(curve.update, None));
					}
				}

				instance->graph = voice.graph;
				instance->staged = std::move(entry.voice);
			}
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
	return _formatStaged || not _stops.empty() || std::ranges::any_of(
		_instances,
		[](ref<const Instance> instance_) {
			return instance_.staged != nullptr || std::ranges::any_of(instance_.values, &Value::dirty) ||
				std::ranges::any_of(instance_.curves, [](ref<const Curve> curve_) { return curve_.update.has_value(); });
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
		auto curves = std::move(batch->curves);
		auto replaces = std::move(batch->replaces);
		*batch = CommandBatch {};
		plays.clear();
		changes.clear();
		stops.clear();
		curves.clear();
		replaces.clear();
		batch->plays = std::move(plays);
		batch->changes = std::move(changes);
		batch->stops = std::move(stops);
		batch->curves = std::move(curves);
		batch->replaces = std::move(replaces);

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
			// No graph between `beginRebuild` and `attach`
			::hg::assertrt(std::ranges::all_of(_instances, [](ref<const Instance> instance_) { return instance_.graph != nullptr; }));

			if (std::exchange(_formatStaged, false)) {
				batch->format = _format;
			}

			for (auto& instance : _instances) {
				if (instance.staged) {
					if (instance.sent) {
						batch->replaces.push_back({ .id = instance.id, .voice = std::move(instance.staged) });

					} else {
						batch->plays.push_back(std::move(instance.staged));
						instance.sent = true;
					}
				}

				for (auto& value : instance.values) {
					if (value.dirty) {
						batch->changes.push_back(
							{ .id = instance.id, .node = value.node, .parameter = value.parameter, .value = value.value }
						);
						value.dirty = false;
					}
				}

				for (auto& curve : instance.curves) {
					if (curve.update) {
						batch->curves.push_back({ .id = instance.id, .update = std::move(*curve.update) });
						curve.update.reset();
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

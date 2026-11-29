#include "GraphRenderer.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Diagnostics;
import Engine.Logging;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	/** Runs `fn_` on scope exit, also while unwinding. */
	template <typename Fn_>
	struct ScopeExit {
		Fn_ fn;

		~ScopeExit() {
			fn();
		}
	};

	template <typename Fn_>
	ScopeExit(Fn_) -> ScopeExit<Fn_>;
}

GraphRenderer::GraphRenderer(
	Shape shape_,
	ref<BlockRegistry> registry_,
	GraphPolicy policy_,
	sptr<graphics::Device> device_,
	ref<engine::Scheduler> scheduler_,
	ref<InterfaceSource> source_,
	const ptr<PipelineGate> gate_,
	SceneCounts counts_
) :
	_shape(std::move(shape_)),
	_registry(registry_),
	_scheduler(scheduler_),
	_source(source_),
	_gate(gate_),
	_counts(std::move(counts_)),
	_device(std::move(device_)),
	_identityDelay(policy_.transientReleaseDelayFrames),
	_blocks(_device),
	_pool(_blocks, policy_),
	_pools(_device),
	_store(_device, _pool, _counts),
	_executor(_device, scheduler_, _pools, &_store, make_uptr<driver::vk::VkRCmdTranslator>()),
	_timeline(_device->vkDevice()) {}

GraphRenderer::~GraphRenderer() {
	// the scheduler must outlive every GraphRenderer: queued compile tasks have to run for `_inflight` to reach zero
	while (_inflight.load() != 0uL) {
		std::this_thread::yield();
	}
	// shortcut: vkDeviceWaitIdle without the queues' submitMutex races a concurrent submit on another renderer, wait on `_timeline` per slot once renderers are torn down while others still submit
	_device->vkDevice().waitIdle();
	for (auto& entry : _deferred) {
		_store.discard(std::move(entry.items));
	}
	// the frame states hand their blocks back to the pool, which is destroyed before `_targets`
	_targets.clear();
}

void GraphRenderer::request(ref<const GraphKey> key_, FeatureSet features_, Settings settings_) {
	const auto requested = std::make_tuple(key_.shape, key_.features, key_.settings);
	{
		concurrent::SpinLock guard { _lock };
		// a deterministic failure stays requested, so a broken key is not recompiled every frame
		if (not _requested.insert(requested).second) {
			return;
		}
	}

	// counted before `exec`: the task may finish before `exec` returns, and the destructor must never miss it
	++_inflight;
	try {
		_scheduler.exec(
			scheduler::task::make_task(
				[this, requested, features = std::move(features_), settings = settings_] {
					ScopeExit done { [this] { --_inflight; } };
					++_compiles;
					try {
						auto result = _compiler.compile(_shape, _registry, features, settings, _source);
						if (result.has_value()) {
							// prepared before it is cached, so a frame never activates a graph whose pipelines were not asked for
							if (_gate != nullptr) {
								const auto& compiled = **result;
								Vector<PipelineHandle> handles(compiled.passes().size());
								for (auto at = 0uz; at < handles.size(); ++at) {
									const auto& pass = compiled.graph().declaration.passes[compiled.passes()[at].index];
									// a record-time view range has no fixed mask to prewarm; its body asks `PassContext::pipelineFor`
									if (pass.effect != nullptr && (pass.maxViews == 0uL || compiled.passStates()[at].viewMask != 0uL)) {
										handles[at] = _gate->prepare(
											PassPipelineDesc {
												pass.effect, Specialisation { .features = compiled.graph().features },
												compiled.passStates()[at]
											},
											Urgency::ePrewarm
										);
									}
								}

								concurrent::SpinLock guard { _lock };
								_handles.insert_or_assign(compiled.key(), std::move(handles));
							}

							_cache.insert(*result);
						} else {
							for (const auto& diagnostic : result.error()) {
								IM_CORE_ERRORF("Render graph compile failed: {}", diagnostic.message());
							}
						}
					} catch (...) {
						IM_CORE_ERROR("Render graph compile threw; the key may be requested again.");
						concurrent::SpinLock guard { _lock };
						_requested.erase(requested);
					}
				}
			)
		);
	} catch (...) {
		--_inflight;
		concurrent::SpinLock guard { _lock };
		_requested.erase(requested);
		throw;
	}
}

FrameResult GraphRenderer::frameUntimed(
	FrameTarget target_,
	ref<const FeatureSet> features_,
	ref<const Settings> settings_,
	const u64 frame_,
	ref<const SwitchState> switches_,
	ref<const ImportMap> imports_,
	ref<const FrameSync> sync_
) {
	const auto key = keyOf(_shape, features_, settings_);

	// a frame that throws or does not render still leaves the recording set
	struct Recording {
		ref<GraphRenderer> self;
		u64 id;
		u64 target;
		u64 value = 0uLL;

		~Recording() {
			concurrent::SpinLock guard { self._lock };
			--self._inUse[target];
			self._recording.erase(id);
			self._lastValue = std::max(self._lastValue, value);
		}
	};

	u64 id;
	ptr<TargetState> target;
	{
		concurrent::SpinLock guard { _lock };
		if (_releasing.contains(target_.key)) {
			throw std::logic_error("A render target cannot render while it is released.");
		}
		// the history ring is shared by all frame slots of a key, so one target records one frame at a time
		if (const auto running = _inUse.find(target_.key); running != _inUse.end() && running->second != 0uL) {
			throw std::logic_error("A render target cannot record two frames at once.");
		}
		// frees what every earlier frame is done with: stamp a batch once all frames that began before it submitted
		// shortcut: isSet and discard run under `_lock`, which also guards `_store`; neither blocks. Upgrade: give the store its own lock and discard outside
		while (not _deferred.empty()) {
			auto& batch = _deferred.front();
			if (batch.value == 0uLL) {
				if (not _recording.empty() && *_recording.begin() < batch.began) {
					break;
				}
				// nothing submitted at all leaves 0, which is free to go
				batch.value = _lastValue;
			}
			if (batch.value != 0uLL && not _timeline.waitable(batch.value)->isSet()) {
				break;
			}
			_store.discard(std::move(batch.items));
			_deferred.pop_front();
		}
		id = _began++;
		_recording.insert(id);
		++_inUse[target_.key];
	}
	Recording recording { *this, id, target_.key };

	{
		concurrent::SpinLock guard { _lock };
		auto& entry = _targets[std::make_pair(target_.key, target_.slot)];
		if (entry == nullptr) {
			entry = make_uptr<TargetState>();
			// every (target, slot) owns an executor slot, so two targets never share one
			entry->execSlot = _nextSlot++;
		}
		target = entry.get();
	}

	// swap, remap and persistent replacement all need an idle slot
	_executor.retire(target->execSlot, _timeline);
	// hysteresis in renderer frames: blocks unused for `transientReleaseDelayFrames` frames go back to the device (design 9.2)
	_pool.tick(id);

	bool changed = false;
	const auto ready = _cache.find(key);
	if (ready.get() == nullptr) {
		request(key, features_, settings_);
	} else if (target->active.get() == nullptr || target->active->key() != key) {
		// shortcut: a failed `activate` rebuilds the FrameState every frame, cache it when pool pressure makes that hot (12.2).
		auto next = make_uptr<FrameState>(_device, _pool, ready, _counts, target_.extent);
		if (next->activate()) {
			// built aside so a throwing factory leaves the old bodies intact
			decltype(target->bodies) bodies {};
			for (const auto& pass : ready->passes()) {
				const auto& factory = ready->graph().declaration.passes[pass.index].body;
				bodies.push_back(factory ? factory() : ErasedBody { nullptr, nullptr });
			}
			target->bodies = std::move(bodies);

			{
				concurrent::SpinLock guard { _lock };
				const auto found = _handles.find(key);
				target->handles = found != _handles.end() ? found->second : Vector<PipelineHandle>(ready->passes().size());
			}

			target->state = std::move(next);
			target->active = Arci<const CompiledGraph> { ready };
			target->extent = target_.extent;
			changed = true;
		}
	}

	if (target->active.get() == nullptr) {
		return FrameResult { .rendered = false, .key = GraphKey {}, .value = 0uLL, .extent = TargetExtent {} };
	}

	// a grown scene count re-plans like a resize, so a spawn grows its buffers without a recompile (design 3)
	if (target->extent.extent != target_.extent.extent || target->state->outgrown()) {
		// built aside as on activation: an in-place remap that fails releases the old backing first
		auto next = make_uptr<FrameState>(_device, _pool, target->active, _counts, target_.extent);
		if (next->activate()) {
			target->state = std::move(next);
			target->extent = target_.extent;
			changed = true;
		} else {
			IM_CORE_ERROR("Render graph remap failed; the target keeps rendering at its previous extent.");
		}
	}

	if (changed) {
		// an acquire below may replace a per-target resource that this target's other frame slots still read
		Vector<u32> own {};
		{
			concurrent::SpinLock guard { _lock };
			for (const auto& entry : _targets) {
				if (entry.first.first == target_.key) {
					own.push_back(entry.second->execSlot);
				}
			}
		}
		for (const auto execSlot : own) {
			_executor.retire(execSlot, _timeline);
		}
	}

	const auto& compiled = *target->active;
	const auto& declaration = compiled.graph().declaration;

	// a missing import fails the frame before anything is acquired or recorded
	DenseMap<u32, DeviceResource> external {};
	for (auto index = 0uz; index < declaration.resources.size(); ++index) {
		const auto& resource = declaration.resources[index];
		if (resource.lifetime == Lifetime::eImported) {
			const auto found = imports_.find(resource.name);
			if (found == imports_.end()) {
				throw std::invalid_argument(std::format("Render graph import '{}' is not supplied.", resource.name));
			}
			// shortcut: extent and usage of imports are not checked (DeviceResource carries neither); upgrade when imports carry their desc
			const auto* declared = std::get_if<ImageDesc>(&resource.desc);
			const auto* views = found->second.resource.views;
			if (declared != nullptr && views != nullptr) {
				const auto mismatch = [&](const StringView field_) {
					throw std::invalid_argument(
						std::format("Render graph import '{}' does not match its declared {}.", resource.name, field_)
					);
				};
				if (views->format() != declared->format) {
					mismatch("format");
				}
				if (views->layers() != declared->layers) {
					mismatch("layers");
				}
				if (views->mips() != declared->mips) {
					mismatch("mips");
				}
				if (views->cube() != declared->cube) {
					mismatch("cube flag");
				}
			}
			if (const auto* buffer = std::get_if<BufferDesc>(&resource.desc); buffer != nullptr) {
				const auto supplied = found->second.resource.size;
				if (supplied == 0uLL) {
					throw std::invalid_argument(
						std::format("Render graph import '{}' is a buffer and must supply its size.", resource.name)
					);
				}
				if (buffer->size.mode == SizeRule::Mode::eFixed && supplied < buffer->size.bytes) {
					throw std::invalid_argument(std::format("Render graph import '{}' is smaller than its declared size.", resource.name));
				}
			}
			external.emplace(static_cast<u32>(index), found->second.resource);
		}
	}

	// shortcut: only an eOnChange pass scopes its persistent outputs by identity, by its trigger import; not the narrowest-input inference of design 16.5
	DenseMap<u32, u64> identityScopes {};
	for (const auto& pass : compiled.passes()) {
		const auto& declared = declaration.passes[pass.index];
		if (declared.runs != RunPolicy::eOnChange) {
			continue;
		}
		if (not declared.trigger.has_value() || declaration.resources[declared.trigger->index].lifetime != Lifetime::eImported) {
			throw std::invalid_argument(std::format("On-change pass '{}' needs an imported trigger.", declared.name));
		}
		const auto scope = PersistentStore::identityScope(imports_.find(declaration.resources[declared.trigger->index].name)->second.identity);
		for (const auto& write : declared.writes) {
			if (declaration.resources[write.view.handle.index].lifetime == Lifetime::ePersistent) {
				identityScopes.emplace(write.view.handle.index, scope);
			}
		}
	}

	// resolved once per frame; a pass whose pipeline is not ready keeps its barriers but its body does not run, and it writes nothing (design 16.4)
	::hg::assertrt(target->handles.size() == compiled.passes().size());
	Vector<bool> skip(compiled.passes().size(), false);
	Vector<nmpt<const accel::AccelerationPipeline>> pipelines(skip.size(), nullptr);
	u32 skipped = 0uL;
	const auto source = dynamic_cast<ptr<PipelineSource>>(_gate);
	if (source != nullptr) {
		for (auto at = 0uz; at < skip.size(); ++at) {
			const auto& effect = compiled.graph().declaration.passes[compiled.passes()[at].index].effect;
			const auto& pass = compiled.graph().declaration.passes[compiled.passes()[at].index];
			if (pass.maxViews > 0uL && compiled.passStates()[at].viewMask == 0uL) {
				continue;
			}

			pipelines[at] = source->resolve(target->handles[at]);
			skip[at] = effect != nullptr && pipelines[at] == nullptr;
			skipped += skip[at] ? 1uL : 0uL;
		}
	}

	/* a history's previous-frame slot resolves from the pseudo handle `index + resources.size()` */
	DenseMap<u32, ptr<const PersistentResource>> backings {};
	/* declared history handles whose previous-frame contents are undefined this frame */
	auto undefinedHistory = std::make_shared<DenseSet<u32>>();
	/* persistent backings: valid once the store saw a write */
	auto persistents = std::make_shared<DenseMap<u32, ptr<const PersistentResource>>>();
	Vector<Executor::Backing> fresh {};
	{
		// the store is not thread safe; resources are only acquired here
		concurrent::SpinLock guard { _lock };
		const auto& resources = declaration.resources;
		// shortcut: `id` is the global frame id, which advances with every target's frames, so with N targets a slow target's entries can expire between its own frames; upgrade = count frames per acquiring scope, or release on wall time
		_store.evictIdentities(id, _identityDelay);
		for (auto index = 0uz; index < resources.size(); ++index) {
			const auto& resource = resources[index];
			ptr<const PersistentResource> backing = nullptr;
			if (resource.lifetime == Lifetime::ePersistent) {
				const auto identity = identityScopes.find(static_cast<u32>(index));
				const auto scope = identity != identityScopes.end() ? identity->second
					: PersistentStore::isTargetRelative(resource.desc) ? PersistentStore::targetScope(target_.key)
					: PersistentStore::deviceScope;
				backing = _store.acquire(resource.name, scope, resource.desc, target->extent, id);
				persistents->emplace(static_cast<u32>(index), backing);
			} else if (resource.lifetime == Lifetime::eHistory) {
				const auto history = _store.history(resource.name, target_.key, resource.desc, target->extent, frame_);
				backing = history.write;
				if (history.read == nullptr || not history.readValid) {
					undefinedHistory->insert(static_cast<u32>(index));
				}
				if (history.read != nullptr) {
					external.emplace(static_cast<u32>(index + resources.size()), history.read->resource);
					fresh.push_back(Executor::Backing { history.read, ResourceHandle { static_cast<u32>(index + resources.size()) } });
				}
			}
			if (backing != nullptr) {
				external.emplace(static_cast<u32>(index), backing->resource);
				fresh.push_back(Executor::Backing { backing, ResourceHandle { static_cast<u32>(index) } });
				backings.emplace(static_cast<u32>(index), backing);
			}
		}
		if (auto replaced = _store.takeReplaced(); not replaced.empty()) {
			_deferred.push_back(Deferred { _began, 0uLL, std::move(replaced) });
		}
	}

	// a run policy skips the body while every persistent output was written; barriers stay (K2, shortcut: upgrade = barrier elision)
	for (auto at = 0uz; at < skip.size(); ++at) {
		const auto& declared = declaration.passes[compiled.passes()[at].index];
		if (skip[at] || declared.runs == RunPolicy::eEveryFrame) {
			continue;
		}
		bool any = false;
		bool all = true;
		for (const auto& write : declared.writes) {
			if (declaration.resources[write.view.handle.index].lifetime == Lifetime::ePersistent) {
				const auto found = persistents->find(write.view.handle.index);
				any = true;
				all = all && found != persistents->end() && found->second != nullptr && _store.isWritten(found->second);
			}
		}
		skip[at] = any && all;
	}

	// shortcut: the caller supplies the state; host tasks will write it from frame data (design 7)
	Vector<u32> selection(compiled.switchTables().size(), 0uL);
	for (auto at = 0uz; at < selection.size(); ++at) {
		const auto& table = compiled.switchTables()[at];
		// `switchIndex` indexes `declaration.branchings`, diverges included
		const auto& branching = compiled.graph().declaration.branchings[table.switchIndex];
		const auto branch = switches_.branchOf(branching.name);
		::hg::assertd(branch < table.branchPasses.size());
		selection[at] = branch < table.branchPasses.size() ? branch : 0uL;
	}
	// passes in unselected branches do not run, so they write nothing
	for (auto at = 0uz; at < selection.size(); ++at) {
		const auto& branches = compiled.switchTables()[at].branchPasses;
		for (auto branch = 0uz; branch < branches.size(); ++branch) {
			for (auto pass = branches[branch].first; branch != selection[at] && pass < branches[branch].first + branches[branch].count; ++
			     pass) {
				skip[pass] = true;
			}
		}
	}
	Vector<u32> writtenIndices {};
	for (auto at = 0uz; at < skip.size(); ++at) {
		if (skip[at]) {
			continue;
		}
		for (const auto& write : compiled.graph().declaration.passes[compiled.passes()[at].index].writes) {
			writtenIndices.push_back(write.view.handle.index);
		}
	}
	/* sorted: the order of `written` is observable */
	std::ranges::sort(writtenIndices);
	writtenIndices.erase(std::unique(writtenIndices.begin(), writtenIndices.end()), writtenIndices.end());
	Vector<ptr<const PersistentResource>> written {};
	for (const auto index : writtenIndices) {
		if (const auto found = backings.find(index); found != backings.end()) {
			written.push_back(found->second);
		}
	}

	// a body stays null where `skip` is set: the pass keeps its barriers
	Vector<ptr<PassBody>> bodies(compiled.passes().size(), nullptr);
	for (auto at = 0uz; at < bodies.size(); ++at) {
		if (not skip[at] && target->bodies[at].get() != nullptr) {
			bodies[at] = dynamic_cast<ptr<PassBody>>(static_cast<ptr<BodyBase>>(target->bodies[at].get()));
		}
	}
	const auto value = _executor.execute(
		compiled,
		*target->state,
		target->execSlot,
		selection,
		bodies,
		_timeline,
		frame_,
		written,
		[map = std::move(external)](const ResourceHandle handle_) -> Opt<DeviceResource> {
			const auto found = map.find(handle_.index);
			if (found == map.end()) {
				return None;
			}

			return SomeVal<DeviceResource>(found->second);
		},
		fresh,
		[this, undefinedHistory, persistents](const ResourceHandle handle_) {
			if (undefinedHistory->contains(handle_.index)) {
				return false;
			}
			const auto found = persistents->find(handle_.index);
			return found == persistents->end() || _store.isWritten(found->second);
		},
		pipelines,
		[gate = _gate, source](ref<const PassPipelineDesc> desc_) -> nmpt<const accel::AccelerationPipeline> {
			return source != nullptr ? source->resolve(gate->prepare(desc_, Urgency::eVisible)) : nullptr;
		},
		sync_
	);
	recording.value = value;
	return FrameResult { .rendered = true, .key = compiled.key(), .value = value, .extent = target->extent, .skipped = skipped };
}

FrameResult GraphRenderer::frame(
	FrameTarget target_,
	ref<const FeatureSet> features_,
	ref<const Settings> settings_,
	const u64 frame_,
	ref<const SwitchState> switches_,
	ref<const ImportMap> imports_,
	ref<const FrameSync> sync_
) {
	const auto began = std::chrono::steady_clock::now();
	const auto overlapped = _gate != nullptr && _gate->inflight() > 0uL;

	/* acquire and present semaphores must be consumed whether or not the frame submitted */
	// shortcut: a throw after frameUntimed submitted consumes the binary semaphores a second time; track the submit in FrameResult once such a throw is seen
	const auto consume = [&] {
		if (sync_.waits.empty() && sync_.signals.empty()) {
			return;
		}

		concurrent::SpinLock submit { _device->graphicsQueue()->submitMutex() };
		driver::vk::submit2(_device->graphicsQueue()->vkQueue(), {}, sync_.waitInfos(), sync_.signalInfos());
	};

	FrameResult result {};
	try {
		result = frameUntimed(target_, features_, settings_, frame_, switches_, imports_, sync_);
	} catch (...) {
		consume();
		throw;
	}

	if (not result.rendered) {
		consume();
		return result;
	}

	const auto micros = static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).
		count());
	const auto inflight = overlapped || (_gate != nullptr && _gate->inflight() > 0uL);

	// the ring is copied under the lock; the median is computed outside it
	FrameTimes before {};
	{
		concurrent::SpinLock guard { _lock };
		if (const auto it = _targets.find(std::make_pair(target_.key, target_.slot)); it != _targets.end()) {
			before = it->second->times;
			it->second->times.push(micros);
		}
	}

	// no hitch verdict before the median has some samples behind it
	const auto p50 = before.size() >= 8uz ? before.p50() : 0uLL;

	if (result.skipped > 0uL) {
		_framesWithSkip.fetch_add(1uLL);
	}

	if (isHitch(micros, p50, inflight)) {
		_hitchFrames.fetch_add(1uLL);
		_hitchMicros.fetch_add(micros - p50);
	}

	return result;
}

void GraphRenderer::release(const u64 targetKey_) {
	Vector<uptr<TargetState>> owned {};
	{
		concurrent::SpinLock guard { _lock };
		if (const auto running = _inUse.find(targetKey_); running != _inUse.end() && running->second != 0uL) {
			throw std::logic_error("A render target cannot be released while one of its frames runs.");
		}
		if (not _releasing.insert(targetKey_).second) {
			throw std::logic_error("A render target cannot be released twice at once.");
		}
	}

	// any exit, a throwing retire included, makes the target usable and releasable again
	struct Releasing {
		ref<GraphRenderer> self;
		u64 target;

		~Releasing() {
			concurrent::SpinLock guard { self._lock };
			self._inUse.erase(target);
			self._releasing.erase(target);
		}
	};
	Releasing releasing { *this, targetKey_ };

	{
		concurrent::SpinLock guard { _lock };
		std::erase_if(_targets, [&](auto& item_) {
			if (item_.first.first == targetKey_) {
				owned.push_back(std::move(item_.second));
				return true;
			}
			return false;
		});
	}
	// Every state retires and the store entry goes even when one release throws; the first failure propagates.
	auto failed = std::exception_ptr {};
	for (const auto& state : owned) {
		try {
			_executor.release(state->execSlot, _timeline);
		} catch (...) {
			if (not failed) {
				failed = std::current_exception();
			}
		}
	}
	owned.clear();
	{
		concurrent::SpinLock guard { _lock };
		_store.releaseTarget(targetKey_);
	}

	if (failed) {
		std::rethrow_exception(failed);
	}
}

u32 GraphRenderer::running(const u64 targetKey_) {
	concurrent::SpinLock guard { _lock };
	const auto entry = _inUse.find(targetKey_);
	return entry != _inUse.end() ? entry->second : 0uL;
}

bool GraphRenderer::ready(ref<const FeatureSet> features_, ref<const Settings> settings_) {
	return _cache.find(keyOf(_shape, features_, settings_)).get() != nullptr;
}

void GraphRenderer::prewarm(ref<const FeatureSet> features_, ref<const Settings> settings_) {
	request(keyOf(_shape, features_, settings_), features_, settings_);
}

u64 GraphRenderer::persistentAllocations() {
	concurrent::SpinLock guard { _lock };
	return _store.allocations();
}

u64 GraphRenderer::persistentLive() {
	concurrent::SpinLock guard { _lock };
	return _store.live();
}

u64 GraphRenderer::persistentWritten() {
	concurrent::SpinLock guard { _lock };
	return _store.writtenCount();
}

u64 GraphRenderer::compiles() const noexcept {
	return _compiles.load();
}

GraphCounters GraphRenderer::counters() const noexcept {
	return GraphCounters {
		.compiles = _compiles.load(),
		.pipelineCreations = _gate != nullptr ? _gate->driverCreates() : 0uLL,
		.allocations = _blocks.allocations() + _store.allocations(),
		.framesWithSkip = _framesWithSkip.load(),
		.hitchFrames = _hitchFrames.load(),
		.hitchMicros = _hitchMicros.load()
	};
}

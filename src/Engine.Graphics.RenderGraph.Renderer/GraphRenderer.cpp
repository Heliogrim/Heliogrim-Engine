#include "GraphRenderer.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Accel.Effect;
import Engine.Asserts;
import Engine.Diagnostics;
import Engine.Logging;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	/** Runs `fn_` on scope exit, also while unwinding. */
	template <typename Fn_>
	struct ScopeExit {
	public:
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
	const GraphPolicy policy_,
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
	_executor(_device, scheduler_, _pools, &_store, make_uptr<driver::vk::VkRCmdTranslator>()) {}

GraphRenderer::~GraphRenderer() {
	// the scheduler must outlive every GraphRenderer: queued compile tasks have to run for `_inflight` to reach zero
	while (_inflight.load() != 0uL) {
		// a stopped scheduler leaks its queue unrun, so the count can never reach zero
		if (_scheduler.getWorkerCount() == 0uz) {
			::hg::panic("GraphRenderer destroyed after its scheduler stopped with compile tasks in flight");
		}

		std::this_thread::yield();
	}

	// vkDeviceWaitIdle needs external sync on every queue; the executor only submits to the graphics queue
	{
		auto submit = concurrent::SpinLock { _device->graphicsQueue()->submitMutex() };
		_device->vkDevice().waitIdle();
	}

	// the device is idle, so only this renderer's retired entries run; other owners keep theirs
	try {
		_device->graphicsQueue()->retire()->drain(reinterpret_cast<u64>(this));
	} catch (...) {
		// a throwing discard must not terminate the destructor
		::hg::assertd(false);
	}

	// the frame states hand their blocks back to the pool, which is destroyed before `_targets`
	_targets.clear();
}

void GraphRenderer::request(ref<const GraphKey> key_, FeatureSet features_, const Settings settings_) {
	const auto requested = std::make_tuple(key_.shape, key_.features, key_.settings); {
		auto guard = concurrent::SpinLock { _lock };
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
					auto done = ScopeExit { [this] { --_inflight; } };
					++_compiles;
					try {
						auto result = _compiler.compile(_shape, _registry, features, settings, _source);
						if (result.has_value()) {
							// prepared before it is cached, so a frame never activates a graph whose pipelines were not asked for
							if (_gate != nullptr) {
								const auto& compiled = **result;
								auto handles = Vector<PipelineHandle>(compiled.passes().size());
								for (auto at = 0uz; at < handles.size(); ++at) {
									const auto& pass = compiled.graph().declaration.passes[compiled.passes()[at].index];
									// a record-time view range has no fixed mask to prewarm; its body asks `PassContext::pipelineFor`
									if (pass.effect != nullptr && (pass.maxViews == 0uL || compiled.passStates()[at].viewMask != 0uL)) {
										const auto kind = accel::pipelineKindOf(*pass.effect);
										if (not kind.has_value()) {
											IM_CORE_ERRORF("Effect '{}' mixes compute with other stages; no pipeline.", pass.effect->getName());
											continue;
										}

										auto desc = PassPipelineDesc {
											pass.effect, Specialisation { .features = compiled.graph().features },
											compiled.passStates()[at]
										};
										desc.kind = *kind;
										handles[at] = _gate->prepare(desc, Urgency::ePrewarm);
									}
								}

								auto guard = concurrent::SpinLock { _lock };
								_handles.insert_or_assign(compiled.key(), std::move(handles));
							}

							_cache.insert(*result);
						} else {
							for (const auto& diagnostic : result.error()) {
								IM_CORE_ERRORF("Render graph compile failed: {}", diagnostic.message());
							}

							// after the logging: a throwing log reaches the catch below, which counts it once
							++_compileFailures;
						}
					} catch (...) {
						// shortcut: a throwing compile is retried every frame without backoff, add one if a compile throws repeatedly
						IM_CORE_ERROR("Render graph compile threw; the key may be requested again.");
						++_compileFailures;
						auto guard = concurrent::SpinLock { _lock };
						_requested.erase(requested);
					}
				}
			)
		);
	} catch (...) {
		--_inflight;
		auto guard = concurrent::SpinLock { _lock };
		_requested.erase(requested);
		throw;
	}
}

FrameResult GraphRenderer::frameUntimed(
	const FrameTarget target_,
	ref<const FeatureSet> features_,
	ref<const Settings> settings_,
	const u64 frame_,
	ref<const SwitchState> switches_,
	ref<const ImportMap> imports_,
	ref<const FrameSync> sync_,
	ref<bool> submitted_
) {
	const auto key = keyOf(_shape, features_, settings_);

	// a frame that throws or does not render still leaves the recording set
	struct Recording {
	public:
		ref<GraphRenderer> self;
		u64 id;
		u64 retireId;
		RenderTargetKey target;

		~Recording() {
			auto guard = concurrent::SpinLock { self._lock };
			--self._inUse[target];
			// end only once the frame executed (timeline signal) or failed, never earlier: the tag must see this frame's value
			self._device->graphicsQueue()->retire()->end(retireId);
		}
	};

	auto id = 0uLL;
	auto retireId = 0uLL;
	auto target = ptr<TargetState> {}; {
		auto guard = concurrent::SpinLock { _lock };
		if (_releasing.contains(target_.key)) {
			throw std::logic_error("A render target cannot render while it is released.");
		}

		// the history ring is shared by all frame slots of a key, so one target records one frame at a time
		if (const auto running = _inUse.find(target_.key); running != _inUse.end() && running->second != 0uL) {
			throw std::logic_error("A render target cannot record two frames at once.");
		}

		id = _began++;
		// the map insert first: a throwing push_back then leaves a count of 0, not a target locked forever
		auto& inUse = _inUse[target_.key];
		// extract never overlaps a fill: begin() stays in Recording, and every snapshot/persistent read of this frame follows it, except GraphFrameDriver's inputs fill (see the shortcut there)
		retireId = _device->graphicsQueue()->retire()->begin();
		++inUse;
	}
	auto recording = Recording { *this, id, retireId, target_.key };
	/**/
	{
		auto guard = concurrent::SpinLock { _lock };
		auto& entry = _targets[std::make_pair(target_.key, target_.slot)];
		if (entry == nullptr) {
			entry = make_uptr<TargetState>();
			// every (target, slot) owns an executor slot, so two targets never share one
			entry->execSlot = _nextSlot++;
		}

		target = entry.get();
	}

	// this slot's pools are reset and a swap or remap replaces its state; replaced persistents are retired instead
	_executor.retire(target->execSlot, vkTimeline());
	// hysteresis in renderer frames: blocks unused for `transientReleaseDelayFrames` frames go back to the device (design 9.2)
	_pool.tick(id);

	// one scene count per name for this whole frame: outgrown() and the readback sizes must agree, or a ring could exceed its buffer
	const auto counts = SceneCounts { [live = _counts, seen = make_sptr<std::map<std::string, u64, std::less<>>>()](const StringView name_) -> u64 {
		if (not live) {
			return 0uLL;
		}

		const auto found = seen->find(name_);
		return found != seen->end() ? found->second : seen->emplace(std::string { name_ }, live(name_)).first->second;
	} };

	// this frame replaced the slot's FrameState: the only frames allowed to rebuild a readback ring (M4)
	auto remapped = false;
	const auto ready = _cache.find(key);
	if (ready.get() == nullptr) {
		request(key, features_, settings_);
	} else if (target->active.get() == nullptr || target->active->key() != key) {
		// shortcut: a failed `activate` rebuilds the FrameState every frame, cache it when pool pressure makes that hot (12.2).
		auto next = make_uptr<FrameState>(_device, _pool, ready, _counts, target_.extent);
		if (next->activate()) {
			// built aside so a throwing factory leaves the old bodies intact
			auto bodies = decltype(target->bodies) {};
			for (const auto& pass : ready->passes()) {
				const auto& factory = ready->graph().declaration.passes[pass.index].body;
				bodies.push_back(factory ? factory() : ErasedBody { nullptr, nullptr });
			}

			target->bodies = std::move(bodies);
			target->readbackBytes.assign(ready->readbacks().size(), 0uLL);
			/**/
			{
				auto guard = concurrent::SpinLock { _lock };
				const auto found = _handles.find(key);
				target->handles = found != _handles.end() ? found->second : Vector<PipelineHandle>(ready->passes().size());
			}

			target->state = std::move(next);
			target->active = Arci<const CompiledGraph> { ready };
			target->extent = target_.extent;
			remapped = true;
		}
	}

	if (target->active.get() == nullptr) {
		return FrameResult { .rendered = false, .key = GraphKey {}, .value = 0uLL, .extent = TargetExtent {} };
	}

	// a grown scene count re-plans like a resize, so a spawn grows its buffers without a recompile (design 3)
	if (target->extent.extent != target_.extent.extent || target->state->outgrown(counts)) {
		// built aside as on activation: an in-place remap that fails releases the old backing first
		auto next = make_uptr<FrameState>(_device, _pool, target->active, _counts, target_.extent);
		if (next->activate()) {
			target->state = std::move(next);
			target->extent = target_.extent;
			remapped = true;
		} else {
			IM_CORE_ERROR("Render graph remap failed; the frame is skipped.");
			return FrameResult { .rendered = false, .key = GraphKey {}, .value = 0uLL, .extent = TargetExtent {} };
		}
	}

	const auto& compiled = *target->active;
	const auto& declaration = compiled.graph().declaration;

	// a missing import fails the frame before anything is acquired or recorded
	auto external = DenseMap<u32, DeviceResource> {};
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
	auto identityScopes = DenseMap<u32, u64> {};
	for (const auto& pass : compiled.passes()) {
		const auto& declared = declaration.passes[pass.index];
		if (declared.runs != RunPolicy::eOnChange) {
			continue;
		}

		if (not declared.trigger.has_value() || declaration.resources[declared.trigger->index].lifetime != Lifetime::eImported) {
			throw std::invalid_argument(std::format("On-change pass '{}' needs an imported trigger.", declared.name));
		}

		const auto scope = PersistentStore::identityScope(
			imports_.find(declaration.resources[declared.trigger->index].name)->second.identity
		);
		for (const auto& write : declared.writes) {
			if (declaration.resources[write.view.handle.index].lifetime == Lifetime::ePersistent) {
				identityScopes.emplace(write.view.handle.index, scope);
			}
		}
	}

	// resolved once per frame; a pass whose pipeline is not ready keeps its barriers but its body does not run, and it writes nothing (design 16.4)
	::hg::assertrt(target->handles.size() == compiled.passes().size());
	auto skip = Vector<bool>(compiled.passes().size(), false);
	auto pipelines = Vector<nmpt<const accel::AccelerationPipeline>>(skip.size(), nullptr);
	auto skipped = u32 { 0uL };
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
	auto backings = DenseMap<u32, ptr<const PersistentResource>> {};
	/* declared history handles whose previous-frame contents are undefined this frame */
	auto undefinedHistory = std::make_shared<DenseSet<u32>>();
	/* persistent backings: valid once the store saw a write */
	auto persistents = std::make_shared<DenseMap<u32, ptr<const PersistentResource>>>();
	auto fresh = Vector<Executor::Backing> {};
	auto replaced = Vector<uptr<PersistentResource>> {}; {
		// the store is not thread safe; resources are only acquired here
		auto guard = concurrent::SpinLock { _lock };
		const auto& resources = declaration.resources;
		// shortcut: `id` is the global frame id, which advances with every target's frames, so with N targets a slow target's entries can expire between its own frames; upgrade = count frames per acquiring scope, or release on wall time
		_store.evictIdentities(id, _identityDelay);
		for (auto index = 0uz; index < resources.size(); ++index) {
			const auto& resource = resources[index];
			auto backing = ptr<const PersistentResource> { nullptr };
			if (resource.lifetime == Lifetime::ePersistent) {
				const auto identity = identityScopes.find(static_cast<u32>(index));
				const auto scope = identity != identityScopes.end() ?
					identity->second :
					PersistentStore::isTargetRelative(resource.desc) ?
					PersistentStore::targetScope(target_.key.value()) :
					PersistentStore::deviceScope;
				backing = _store.acquire(resource.name, scope, resource.desc, target->extent, id);
				persistents->emplace(static_cast<u32>(index), backing);
			} else if (resource.lifetime == Lifetime::eHistory) {
				const auto history = _store.history(resource.name, target_.key.value(), resource.desc, target->extent, frame_);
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

		replaced = _store.takeReplaced();
	}

	if (not replaced.empty()) {
		// may still be read by every frame that began before now; freed once the timeline passes them
		// outside `_lock`: a closed queue runs the item inline, which takes `_lock`
		_device->graphicsQueue()->retire()->defer(
			[this, items = std::move(replaced)]() mutable {
				auto guard = concurrent::SpinLock { _lock };
				_store.discard(std::move(items));
			},
			reinterpret_cast<u64>(this)
		);
	}

	// a run policy skips the body while every persistent output was written; barriers stay (K2, shortcut: upgrade = barrier elision)
	for (auto at = 0uz; at < skip.size(); ++at) {
		const auto& declared = declaration.passes[compiled.passes()[at].index];
		if (skip[at] || declared.runs == RunPolicy::eEveryFrame) {
			continue;
		}

		auto any = false;
		auto all = true;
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
	auto selection = Vector<u32>(compiled.switchTables().size(), 0uL);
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

	/**/
	target->readbacks.clear();

	// execute throws only before or at submit, so claimed slots are still unused
	auto armed = true;
	const ScopeExit rollback { [&] {
		if (not armed) {
			return;
		}

		for (const auto& entry : target->readbacks) {
			entry.ring->release(entry.slot);
		}

		target->readbacks.clear();
	} };

	const auto& readbacks = compiled.readbacks();
	if (not readbacks.empty()) {
		// bytes are re-derived from the current extent each frame; a slot rebuilds only when its own wanted bytes changed (M4), so slots at different extents never churn
		// committed to the target only after the rings are published: a throwing ring build then retries next frame
		const auto previous = target->readbackWanted;
		auto wanted = Vector<u64> {};
		wanted.resize(readbacks.size());
		for (auto at = 0uz; at < readbacks.size(); ++at) {
			wanted[at] = readbackBytes(declaration.resources[readbacks[at].source.handle.index].desc, readbacks[at].source, target->extent, counts);
		}

		const auto changed = remapped || not std::ranges::equal(previous, wanted);

		// one ring per readback, shared by the key's slots; a slot on a graph other than the shared record's graph gets no readback until it remaps (sanctioned skip like M3: rebuilding would break M4 and ping-pong the shared rings)
		auto same = false;
		auto dropped = false;
		auto missing = false;
		auto base = Vector<sptr<ReadbackRing>> {};
		auto baseGraph = GraphKey {};
		withLock(
			_lock,
			[&] {
				const auto found = _rings.find(target_.key);
				missing = found == _rings.end();
				same = not missing && found->second.graph == compiled.key() && found->second.rings.size() == readbacks.size();
				if (not missing) {
					base = found->second.rings;
					baseGraph = found->second.graph;
				}

				if (not same) {
					dropped = not target->rings.empty();
					target->rings.clear();
				} else if (not std::ranges::equal(target->rings, found->second.rings)) {
					target->rings = found->second.rings;
				}
			}
		);

		if (dropped) {
			IM_CORE_WARN("Readback rings dropped for a slot on a different graph; no readback until it remaps.");
		}

		auto rebuild = not same && (changed || missing);
		for (auto at = 0uz; same && changed && not rebuild && at < readbacks.size(); ++at) {
			rebuild = target->rings[at]->bytes() != wanted[at];
		}

		if (rebuild) {
			// a ring whose bytes did not change stays
			auto next = Vector<sptr<ReadbackRing>> {};
			auto built = 0uz;
			for (auto at = 0uz; at < readbacks.size(); ++at) {
				if (same && target->rings[at]->bytes() == wanted[at]) {
					next.push_back(target->rings[at]);
					continue;
				}

				next.push_back(make_sptr<ReadbackRing>(_device, String { readbacks[at].name }, wanted[at], frameSlots + 1u));
				++built;
			}

			// publish only over the record this decision was based on; a concurrent publisher wins and our rings are dropped
			auto old = Vector<sptr<ReadbackRing>> {};
			auto published = false;
			withLock(
				_lock,
				[&] {
					auto& record = _rings[target_.key];
					if (std::ranges::equal(record.rings, base) && record.graph == baseGraph) {
						old = std::move(record.rings);
						record.graph = compiled.key();
						record.rings = next;
						_ringAllocations.fetch_add(built);
						published = true;
					} else if (record.graph == compiled.key() && record.rings.size() == readbacks.size()) {
						target->rings = record.rings;
					} else {
						target->rings.clear();
					}
				}
			);

			if (published) {
				target->rings = std::move(next);
			}

			if (not old.empty()) {
				// an in-flight frame may still copy into the old rings
				_device->graphicsQueue()->retire()->defer([old = std::move(old)]() mutable { old.clear(); }, reinterpret_cast<u64>(this));
			}
		}

		target->readbackWanted = wanted;

		for (auto at = 0uz; at < readbacks.size(); ++at) {
			const auto& entry = readbacks[at];
			if (skip[entry.position]) {
				continue;
			}

			// another slot's extent owns the shared ring: this slot's copy is skipped without a claim (M3)
			if (target->rings.size() != readbacks.size() || target->rings[at]->bytes() != wanted[at]) {
				skip[entry.position] = true;
				continue;
			}

			auto& ring = *target->rings[at];
			// a zero-byte buffer has nothing to copy, and a zero-size copy is invalid
			if (wanted[at] == 0uLL) {
				skip[entry.position] = true;
				continue;
			}

			const auto& desc = declaration.resources[entry.source.handle.index].desc;
			if (std::holds_alternative<BufferDesc>(desc)) {
				auto have = 0uLL;
				if (const auto resolved = external.find(entry.source.handle.index); resolved != external.end()) {
					have = resolved->second.size;
				} else if (const auto owned = target->state->resource(entry.source.handle); owned.has_value()) {
					have = owned->size;
				}

				// an import of a scene-count buffer is not checked against the ring's bytes: too small skips the copy (no claim)
				if (have < ring.bytes()) {
					if (not _warnedSmallImport.exchange(true)) {
						Logger::warn("Readback '{}' skipped: its imported buffer is smaller than the readback needs.", ring.name());
					}
					skip[entry.position] = true;
					continue;
				}
			} else {
				// invariant: imports never change an image's extent, the pass context resolves it from the frame state, not from this slot's
				::hg::assertrt(readbackBytes(desc, entry.source, target->state->target(), counts) == ring.bytes());
			}

			// a full ring skips the copy and never blocks (QL4)
			const auto slot = ring.claim(frame_);
			if (not slot.has_value()) {
				skip[entry.position] = true;
				continue;
			}

			if (target->readbackBytes[at] != ring.bytes()) {
				target->bodies[entry.position] = makeBody<ReadbackCopyBody>(
					entry.source, entry.target, std::holds_alternative<ImageDesc>(desc), ring.bytes()
				);
				target->readbackBytes[at] = ring.bytes();
			}

			external.emplace(entry.target.index, ring.resource(slot.value()));
			target->readbacks.push_back(
				ReadbackResult {
					.handle = entry.handle, .name = ring.name(), .value = 0uLL, .frame = frame_, .slot = slot.value(), .ring = target->rings[at]
				}
			);
		}
	}
	/**/

	auto writtenIndices = Vector<u32> {};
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
	auto written = Vector<ptr<const PersistentResource>> {};
	for (const auto index : writtenIndices) {
		if (const auto found = backings.find(index); found != backings.end()) {
			written.push_back(found->second);
		}
	}

	// a body stays null where `skip` is set: the pass keeps its barriers
	auto bodies = Vector<ptr<PassBody>>(compiled.passes().size(), nullptr);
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
		vkTimeline(),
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

	armed = false;
	submitted_ = true;
	for (auto& entry : target->readbacks) {
		entry.value = value;
	}

	return FrameResult {
		.rendered = true, .key = compiled.key(), .value = value, .extent = target->extent, .skipped = skipped, .readbacks = target->readbacks
	};
}

FrameResult GraphRenderer::frame(
	const FrameTarget target_,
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
	const auto consume = [&] {
		if (sync_.waits.empty() && sync_.signals.empty()) {
			return;
		}

		auto submit = concurrent::SpinLock { _device->graphicsQueue()->submitMutex() };
		sync_.submit(_device->graphicsQueue()->vkQueue());
	};

	auto result = FrameResult {};
	auto submitted = false;
	try {
		result = frameUntimed(target_, features_, settings_, frame_, switches_, imports_, sync_, submitted);
	} catch (...) {
		if (not submitted) {
			consume();
		}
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
	auto before = FrameTimes {}; {
		auto guard = concurrent::SpinLock { _lock };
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

void GraphRenderer::release(const RenderTargetKey targetKey_) {
	auto owned = Vector<uptr<TargetState>> {};
	auto rings = KeyRings {};
	withLock(
		_lock,
		[&] {
			if (const auto running = _inUse.find(targetKey_); running != _inUse.end() && running->second != 0uL) {
				throw std::logic_error("A render target cannot be released while one of its frames runs.");
			}

			if (not _releasing.insert(targetKey_).second) {
				throw std::logic_error("A render target cannot be released twice at once.");
			}
		}
	);

	// any exit, a throwing retire included, makes the target usable and releasable again
	struct Releasing {
	public:
		ref<GraphRenderer> self;
		RenderTargetKey target;

		~Releasing() {
			auto guard = concurrent::SpinLock { self._lock };
			self._inUse.erase(target);
			self._releasing.erase(target);
		}
	};
	auto releasing = Releasing { *this, targetKey_ };
	withLock(
		_lock,
		[&] {
			if (const auto found = _rings.find(targetKey_); found != _rings.end()) {
				rings = std::move(found->second);
				_rings.erase(found);
			}

			erase_if(
				_targets,
				[&](auto& item_) {
					if (item_.first.first == targetKey_) {
						owned.push_back(std::move(item_.second));
						return true;
					}

					return false;
				}
			);
		}
	);

	// Every state retires and the store entry goes even when one release throws; the first failure propagates.
	auto failed = std::exception_ptr {};
	for (const auto& state : owned) {
		try {
			_executor.release(state->execSlot, vkTimeline());
		} catch (...) {
			if (not failed) {
				failed = std::current_exception();
			}
		}
	}

	owned.clear();

	if (not rings.rings.empty()) {
		// a retired frame may still copy into them
		_device->graphicsQueue()->retire()->defer([rings = std::move(rings.rings)]() mutable { rings.clear(); }, reinterpret_cast<u64>(this));
	}

	withLock(_lock, [&] { _store.releaseTarget(targetKey_.value()); });

	if (failed) {
		std::rethrow_exception(failed);
	}
}

u32 GraphRenderer::running(const RenderTargetKey targetKey_) {
	auto guard = concurrent::SpinLock { _lock };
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
	auto guard = concurrent::SpinLock { _lock };
	return _store.allocations();
}

u64 GraphRenderer::persistentLive() {
	auto guard = concurrent::SpinLock { _lock };
	return _store.live();
}

u64 GraphRenderer::persistentWritten() {
	auto guard = concurrent::SpinLock { _lock };
	return _store.writtenCount();
}

u64 GraphRenderer::compiles() const noexcept {
	return _compiles.load();
}

u32 GraphRenderer::inflightCompiles() const noexcept {
	return _inflight.load();
}

GraphCounters GraphRenderer::counters() const noexcept {
	return GraphCounters {
		.compiles = _compiles.load(),
		.pipelineCreations = _gate != nullptr ? _gate->driverCreates() : 0uLL,
		.allocations = _blocks.allocations() + _store.allocations(),
		.framesWithSkip = _framesWithSkip.load(),
		.hitchFrames = _hitchFrames.load(),
		.hitchMicros = _hitchMicros.load(),
		.ringAllocations = _ringAllocations.load(),
		.compileFailures = _compileFailures.load()
	};
}

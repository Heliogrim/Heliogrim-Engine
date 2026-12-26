module;

module Engine.Accel.Storage;

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Asserts;
import Engine.Logging;
import Engine.Scheduler;
import std;

using namespace hg::engine::accel;
using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	enum EntryState : u8 {
		eQueued,
		eCompiling,
		eReady,
		eFailed,
		/** Keyed to an entry that already exists; `Entry::forward` names it. */
		eForwarded
	};

	[[nodiscard]] u64 microsSince(const std::chrono::steady_clock::time_point from_) noexcept;
	[[nodiscard]] u64 percentile(ref<const Vector<u64>> sorted_, const u64 percent_) noexcept;
}

struct PipelineCache::Entry {
	u32 index = 0uL;
	PipelineStateKey key;
	smr<const AccelerationEffect> effect;
	Opt<MaterialFunctionSetRef> material = None;
	Opt<Handle> fallback = None;
	Urgency urgency = Urgency::ePrewarm;
	std::chrono::steady_clock::time_point requested = std::chrono::steady_clock::now();
	/** Written before the release store of `eReady`. */
	smr<const AccelerationPipeline> pipeline;
	std::atomic<u8> state { eQueued };
	/** A visible pre-key miss is keyed by its task; `key` is incomplete until then. */
	bool keyed = true;
	/** Written before the release store of `eForwarded`. */
	u32 forward = 0uL;

	/** Guarded by the cache lock. */
	Vector<Promise<Result>> waiters;
};

size_t PipelineCache::PreKeyHash::operator()(ref<const PreKey> key_) const noexcept {
	return (*this)(PreKeyView { key_.effect.get(), key_.state, key_.kind, key_.material });
}

size_t PipelineCache::PreKeyHash::operator()(ref<const PreKeyView> key_) const noexcept {
	size_t seed = std::hash<const void*> {}(key_.effect);
	hash::hashCombine(seed, hashOf(key_.state));
	hash::hashCombine(seed, static_cast<size_t>(key_.kind));
	hash::hashCombine(seed, static_cast<size_t>(key_.material.has_value()));
	if (key_.material.has_value()) {
		hash::hashCombine(seed, static_cast<size_t>(key_.material->set->hash()));
	}
	return seed;
}

PipelineCache::PipelineCache(
	ref<Scheduler> scheduler_,
	ref<PipelineBackend> backend_,
	ref<ArtifactStore> artifacts_,
	const ptr<VariantPolicy> policy_,
	const u32 inflight_
) :
	_scheduler(scheduler_),
	_backend(backend_),
	_artifacts(artifacts_),
	_policy(policy_),
	_inflight(std::max(inflight_, 1u)) {}

// shortcut: queued entries at shutdown stay unresolved and an execResolved throw leaves _running/_live held so this waits forever, resolve queued entries as failed when shutdown needs to be robust
PipelineCache::~PipelineCache() {
	auto idle = bool { false };
	{
		auto guard = concurrent::SpinLock { _lock };
		_closing = true;
		idle = _live == 0uL;
	}

	if (idle) {
		_stopped.set();
	}

	_stopped.wait();
}

PipelineCache::Handle PipelineCache::request(ref<const PassPipelineDesc> desc_, const Urgency urgency_) {

	// Features reach the pipeline only through the shader key (toggles and outputs), so they are not keyed twice.
	// shortcut: hashes the request before the hit test and takes the spin lock per hop, intern the pre key when request cost shows in frame profiles
	const auto pre = PreKeyView { desc_.effect.get(), desc_.state, desc_.kind, desc_.material };
	auto result = Handle {};
	auto deferred = ptr<Entry> { nullptr };
	auto workGraph = bool { false };

	/* all three need `_lock` */
	const auto lookup = [&](const ptr<const PipelineStateKey> key_) -> bool {
		auto index = u32 { 0uL };
		if (const auto known = _preIndex.find(pre); known != _preIndex.end()) {
			index = known->second;

		} else if (key_ != nullptr) {
			const auto byKey = _index.find(*key_);
			if (byKey == _index.end()) {
				return false;
			}

			index = byKey->second;
			_preIndex.insert_or_assign(PreKey { desc_.effect, desc_.state, desc_.kind, desc_.material }, index);

		} else {
			return false;
		}

		if (urgency_ == Urgency::ePrewarm) {
			++_counters.hitsT0;
		}

		result = Handle { index };
		return true;
	};
	const auto makeEntry = [&](PipelineStateKey entryKey_, const u8 initial_) -> ref<Entry> {
		auto entry = make_uptr<Entry>();
		entry->index = static_cast<u32>(_entries.size());
		entry->key = std::move(entryKey_);
		entry->effect = desc_.effect;
		entry->material = desc_.material;
		entry->fallback = (desc_.fallback.has_value() && desc_.fallback->index < _entries.size()) ? desc_.fallback : None;
		entry->urgency = urgency_;
		entry->state.store(initial_, std::memory_order::relaxed);
		_preIndex.insert_or_assign(PreKey { desc_.effect, desc_.state, desc_.kind, desc_.material }, entry->index);
		_entries.push_back(std::move(entry));
		return *_entries.back();
	};

	{
		auto guard = concurrent::SpinLock { _lock };
		if (lookup(nullptr)) {
			return result;
		}

		if (desc_.kind == PipelineKind::eWorkGraph) {
			++_counters.failures;
			result = Handle { makeEntry(PipelineStateKey { .kind = desc_.kind, .state = desc_.state }, eFailed).index };
			workGraph = true;

		} else if (urgency_ == Urgency::eVisible) {
			// keyed by its own task: the pass build behind `shaderKeyOf` must not run on the frame lane
			auto& entry = makeEntry(PipelineStateKey { .kind = desc_.kind, .state = desc_.state }, eQueued);
			entry.keyed = false;
			_pendingVisible.push_back(entry.index);
			result = Handle { entry.index };
			deferred = takeNextLocked();
		}
	}

	if (workGraph) {
		Logger::error("Pipeline kind work graph has no creation path; effect '{}' is not retried.", desc_.effect->getName());
		return result;
	}

	if (urgency_ == Urgency::eVisible) {
		if (deferred != nullptr) {
			start(*deferred);
		}

		return result;
	}

	auto shaders = _backend.shaderKeyOf(BackendRequest { .effect = desc_.effect, .state = desc_.state, .kind = desc_.kind, .material = desc_.material });
	if (not shaders.has_value()) {
		{
			auto guard = concurrent::SpinLock { _lock };
			if (lookup(nullptr)) {
				return result;
			}

			++_counters.failures;
			result = Handle { makeEntry(PipelineStateKey {}, eFailed).index };
		}

		Logger::error("Failed to key pipeline for effect '{}'; it is not retried.", desc_.effect->getName());
		return result;
	}

	PipelineStateKey key {
		.shaders = std::move(shaders).value(),
		.kind = desc_.kind,
		.state = desc_.state
	};

	auto admission = Admission {};
	if (_policy != nullptr) {
		auto stats = VariantStats {};
		{
			auto guard = concurrent::SpinLock { _lock };
			if (lookup(&key)) {
				return result;
			}

			stats = VariantStats { .entries = _entries.size(), .inflight = _running };
		}

		admission = _policy->admit(key, stats);
	}

	auto aliasMissing = bool { false };
	auto next = ptr<Entry> { nullptr };
	{
		auto guard = concurrent::SpinLock { _lock };

		if (lookup(&key)) {
			return result;
		}

		const auto aliased = (admission.admit == Admit::eAlias && admission.alias.has_value()) ?
			_index.find(*admission.alias) :
			_index.end();

		if (admission.admit == Admit::eFallbackOnly) {
			auto& entry = makeEntry(std::move(key), eFailed);
			_index.insert_or_assign(entry.key, entry.index);
			result = Handle { entry.index };

		} else if (aliased != _index.end()) {
			const auto target = aliased->second;
			_preIndex.insert_or_assign(PreKey { desc_.effect, desc_.state, desc_.kind, desc_.material }, target);
			_index.insert_or_assign(std::move(key), target);
			result = Handle { target };

		} else {
			aliasMissing = admission.admit == Admit::eAlias;
			auto& entry = makeEntry(std::move(key), eQueued);
			_index.insert_or_assign(entry.key, entry.index);
			++_counters.misses;
			(entry.urgency == Urgency::eVisible ? _pendingVisible : _pendingPrewarm).push_back(entry.index);
			result = Handle { entry.index };
		}

		// shortcut: alias targets inherit the first requester's urgency and fallback; revisit with the variant budget
		next = takeNextLocked();
	}

	if (aliasMissing) {
		Logger::warn("Policy aliased effect '{}' to a key without an entry; compiling its own key.", desc_.effect->getName());
	}

	if (next != nullptr) {
		start(*next);
	}

	return result;
}

void PipelineCache::attachLoad(Future<void> loaded_) {
	{
		auto guard = concurrent::SpinLock { _lock };
		::hg::assertrt(_entries.empty() && not _loadAttached.load(std::memory_order::relaxed));
	}

	_load.emplace(std::move(loaded_));
	_loadAttached.store(true, std::memory_order::release);
}

Future<PipelineCache::Result> PipelineCache::await(const Handle handle_) {
	::hg::assertrt(scheduler::resolveLane(scheduler::Lane::eInherit) != scheduler::Lane::eFrame);

	{
		auto guard = concurrent::SpinLock { _lock };
		if (handle_.index < _entries.size()) {
			auto* entryPtr = _entries[handle_.index].get();
			// a forwarded entry waits on its target, which never forwards
			if (entryPtr->state.load(std::memory_order::acquire) == eForwarded) {
				entryPtr = _entries[entryPtr->forward].get();
			}

			auto& entry = *entryPtr;
			if (entry.state.load(std::memory_order::acquire) < eReady) {
				auto promise = Promise<Result> {};
				auto future = promise.future();
				entry.waiters.push_back(std::move(promise));
				return future;
			}
		}
	}

	return Future<Result>::ready(resolve(handle_));
}

PipelineCache::Result PipelineCache::resolve(const Handle handle_) const noexcept {
	auto handle = handle_;
	// a forward/fallback cycle would spin forever; no walk legitimately visits more entries than exist
	for (size_t hops = 0uLL;; ++hops) {
		auto entry = ptr<Entry> { nullptr };
		{
			auto guard = concurrent::SpinLock { _lock };
			if (handle.index >= _entries.size() || hops > _entries.size()) {
				return nullptr;
			}

			entry = _entries[handle.index].get();
		}

		if (entry->state.load(std::memory_order::acquire) == eReady) {
			return entry->pipeline.get();
		}

		if (entry->state.load(std::memory_order::acquire) == eForwarded) {
			// targets are keyed entries, which never forward, so this ends at once
			handle = Handle { entry->forward };
			continue;
		}

		if (not entry->fallback.has_value()) {
			return nullptr;
		}

		// fallbacks name entries that existed at request time, so indices strictly decrease
		handle = *entry->fallback;
	}
}

u64 PipelineCache::driverCreates() const noexcept {
	auto guard = concurrent::SpinLock { _lock };
	return _counters.driverCreates;
}

CacheCounters PipelineCache::counters() const {
	CacheCounters out;
	Vector<u64> sorted;
	{
		auto guard = concurrent::SpinLock { _lock };
		out = _counters;
		const auto count = std::min(_createTotal, _createMicros.size());
		sorted.assign(_createMicros.begin(), _createMicros.begin() + static_cast<std::ptrdiff_t>(count));
	}

	std::ranges::sort(sorted);
	out.driverCreateMicrosP50 = percentile(sorted, 50uLL);
	out.driverCreateMicrosP95 = percentile(sorted, 95uLL);
	return out;
}

u32 PipelineCache::inflight() const noexcept {
	return _creating.load();
}

u32 PipelineCache::outstanding() const {
	auto guard = concurrent::SpinLock { _lock };
	return _running + static_cast<u32>(_pendingVisible.size() + _pendingPrewarm.size());
}

void PipelineCache::awaitLoaded() {
	if (not _loadAttached.load(std::memory_order::acquire) || _loaded.isSet()) {
		return;
	}

	if (not _loadClaimed.test_and_set(std::memory_order::acq_rel)) {
		// failure (dropped promise) is deliberately ignored: cold start
		try {
			(void)hg::await(std::move(*_load));
		} catch (...) {}

		_loaded.set();
		return;
	}

	_loaded.wait();
}

ptr<PipelineCache::Entry> PipelineCache::takeNextLocked() {
	if (_closing || _running >= _inflight) {
		return nullptr;
	}

	auto& queue = _pendingVisible.empty() ? _pendingPrewarm : _pendingVisible;
	if (queue.empty()) {
		return nullptr;
	}

	const auto next = _entries[queue.front()].get();
	queue.pop_front();
	++_running;
	++_live;
	return next;
}

void PipelineCache::start(ref<Entry> entry_) {
	const auto lane = entry_.urgency == Urgency::eVisible ? scheduler::Lane::eInteractive : scheduler::Lane::eBackground;
	// resolved lane pushed as is: exec would lower it to the calling fiber's lane
	_scheduler.execResolved(scheduler::task::make_task([this, entry = std::addressof(entry_)] { run(*entry); }, lane));
}

void PipelineCache::run(ref<Entry> entry_) {

	entry_.state.store(eCompiling, std::memory_order::relaxed);

	Vector<Promise<Result>> waiters;
	auto create = bool { true };
	auto createMicros = u64 { 0uLL };
	smr<const AccelerationPipeline> created;
	auto hit = ptr<const PipelineArtifact> { nullptr };
	auto capture = PipelineArtifact {};
	auto feedback = CreationFeedback {};
	auto captured = bool { false };
	auto hitUsed = bool { false };
	// an exception below takes the failed-compile path, so the slot, the waiters and the shutdown latch are still released
	try {
		create = entry_.keyed || key(entry_, waiters);
		if (create) {
			awaitLoaded();
			hit = _artifacts.find(entry_.key.shaders);
			const auto began = std::chrono::steady_clock::now();
			// counted only around the driver call; a throwing backend still releases it
			++_creating;
			struct Creating {
				std::atomic<u32>& count;

				~Creating() {
					--count;
				}
			} creating { _creating };
			created = _backend.create(
				BackendRequest { .effect = entry_.effect, .state = entry_.key.state, .kind = entry_.key.kind, .hit = hit, .capture = std::addressof(capture), .feedback = std::addressof(feedback), .material = entry_.material }
			);
			createMicros = microsSince(began);
			// the driver's own measure excludes our wall-clock overhead (shader modules, layouts)
			if (feedback.valid) {
				createMicros = feedback.micros;
			}
		}

		const auto compiled = created != nullptr;
		// a backend that could not use `hit` falls back to a full compile and leaves `capture` filled
		captured = compiled && not capture.stages.empty();
		hitUsed = compiled && hit != nullptr && not captured;
		if (captured) {
			if (hit != nullptr) {
				Logger::warn("Stored pipeline artifact for effect '{}' is unusable; compiled in full.", entry_.effect->getName());
				_artifacts.replace(entry_.key.shaders, hit, std::move(capture));

			} else {
				_artifacts.insert(entry_.key.shaders, std::move(capture));
			}
		}
	} catch (...) {
		create = true;
		created = nullptr;
		hitUsed = false;
		Logger::error("Creating a pipeline for effect '{}' threw.", entry_.effect->getName());
	}

	const auto ok = created != nullptr;
	auto next = ptr<Entry> { nullptr };
	{
		auto guard = concurrent::SpinLock { _lock };

		if (create) {
			++_counters.driverCreates;
			_counters.driverCreateMicrosMax = std::max(_counters.driverCreateMicrosMax, createMicros);
			_createMicros[_createTotal++ % _createMicros.size()] = createMicros;
			const auto sinceRequest = microsSince(entry_.requested);
			_counters.timeToVariantMicrosMax = std::max(_counters.timeToVariantMicrosMax, sinceRequest);
			_counters.timeToVariantMicrosSum += sinceRequest;

			if (hitUsed) {
				++_counters.hitsT1a;

			} else if (ok) {
				++_counters.fullCompiles;
			}

			/* T1b counts independently of T1a: a T1a hit may also be a driver hit */
			if (feedback.driverCacheHit) {
				++_counters.hitsT1bDriver;
			}

			if (ok) {
				entry_.pipeline = std::move(created);

			} else {
				++_counters.failures;
			}

			entry_.state.store(ok ? eReady : eFailed, std::memory_order::release);
			waiters = std::move(entry_.waiters);
		}

		--_running;
		next = takeNextLocked();
	}

	if (create && not ok) {
		Logger::error(
			"Failed to create pipeline for effect '{}' (key {:#x}); it is not retried.",
			entry_.effect->getName(),
			static_cast<u64>(PipelineStateKeyHash {}(entry_.key))
		);
	}

	const auto resolved = resolve(Handle { entry_.index });
	for (auto& waiter : waiters) {
		waiter.resolve(Result { resolved });
	}

	if (next != nullptr) {
		start(*next);
	}

	auto last = bool { false };
	{
		auto guard = concurrent::SpinLock { _lock };
		last = --_live == 0uL && _closing;
	}

	// last touch of `this`: the destructor may return right after the set; only one task sees `last`, as nothing starts once closing
	if (last) {
		_stopped.set();
	}
}

bool PipelineCache::key(ref<Entry> entry_, ref<Vector<Promise<Result>>> waiters_) {
	auto shaders = _backend.shaderKeyOf(BackendRequest { .effect = entry_.effect, .state = entry_.key.state, .kind = entry_.key.kind, .material = entry_.material });
	if (not shaders.has_value()) {
		{
			auto guard = concurrent::SpinLock { _lock };
			++_counters.failures;
			entry_.state.store(eFailed, std::memory_order::release);
			waiters_ = std::move(entry_.waiters);
		}

		Logger::error("Failed to key pipeline for effect '{}'; it is not retried.", entry_.effect->getName());
		return false;
	}

	entry_.key.shaders = std::move(shaders).value();

	/* all three need `_lock` */
	const auto finish = [&](const u8 state_) {
		entry_.state.store(state_, std::memory_order::release);
		waiters_ = std::move(entry_.waiters);
	};
	const auto forwardTo = [&](const u32 target_) {
		auto& target = *_entries[target_];
		entry_.forward = target_;
		// a target still compiling completes the waiters with its own result
		if (target.state.load(std::memory_order::acquire) < eReady) {
			std::ranges::move(entry_.waiters, std::back_inserter(target.waiters));
			entry_.waiters.clear();
		}

		finish(eForwarded);
	};
	const auto forwarded = [&]() -> bool {
		const auto known = _index.find(entry_.key);
		if (known == _index.end()) {
			return false;
		}

		forwardTo(known->second);
		return true;
	};

	auto stats = VariantStats {};
	{
		auto guard = concurrent::SpinLock { _lock };
		if (forwarded()) {
			return false;
		}

		stats = VariantStats { .entries = _entries.size(), .inflight = _running };
	}

	const auto admission = _policy != nullptr ? _policy->admit(entry_.key, stats) : Admission {};

	auto aliasMissing = bool { false };
	{
		auto guard = concurrent::SpinLock { _lock };
		if (forwarded()) {
			return false;
		}

		const auto aliased = (admission.admit == Admit::eAlias && admission.alias.has_value()) ?
			_index.find(*admission.alias) :
			_index.end();
		if (admission.admit == Admit::eFallbackOnly) {
			_index.insert_or_assign(entry_.key, entry_.index);
			finish(eFailed);
			return false;
		}

		if (aliased != _index.end()) {
			const auto target = aliased->second;
			_index.insert_or_assign(entry_.key, target);
			forwardTo(target);
			return false;
		}

		aliasMissing = admission.admit == Admit::eAlias;
		_index.insert_or_assign(entry_.key, entry_.index);
		++_counters.misses;
	}

	if (aliasMissing) {
		Logger::warn("Policy aliased effect '{}' to a key without an entry; compiling its own key.", entry_.effect->getName());
	}

	return true;
}

/**/

namespace {
	[[nodiscard]] u64 microsSince(const std::chrono::steady_clock::time_point from_) noexcept {
		const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from_);
		return static_cast<u64>(elapsed.count());
	}

	[[nodiscard]] u64 percentile(ref<const Vector<u64>> sorted_, const u64 percent_) noexcept {
		if (sorted_.empty()) {
			return 0uLL;
		}

		const auto rank = static_cast<size_t>((static_cast<u64>(sorted_.size()) * percent_) / 100uLL);
		return sorted_[std::min(rank, sorted_.size() - 1uz)];
	}
}

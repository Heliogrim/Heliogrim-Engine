module Engine.Cell;

import std;

using namespace hg::engine::cell;
using namespace hg;

namespace {
	struct Want {
		u8 priorityClass = std::numeric_limits<u8>::max();
		f64 distance = std::numeric_limits<f64>::max();
		ptr<const math::WorldPosition> nearest = nullptr;
		bool load = false;
		bool active = false;
		bool keepActive = false;
	};

	[[nodiscard]] bool before(ref<const Want> l_, ref<const Want> r_) noexcept {
		return l_.priorityClass != r_.priorityClass ? l_.priorityClass < r_.priorityClass : l_.distance < r_.distance;
	}
}

CellStreamer::CellStreamer(
	ref<const CellManifest> manifest_,
	ref<CellIndex> index_,
	ref<CellBackend> backend_,
	ref<const StepClock> clock_,
	ref<const StreamingBudgets> budgets_,
	ref<diag::DiagnosticSink> sink_
) :
	_manifest(std::addressof(manifest_)),
	_index(std::addressof(index_)),
	_backend(std::addressof(backend_)),
	_clock(std::addressof(clock_)),
	_sink(std::addressof(sink_)),
	_budgets(budgets_),
	_picker(manifest_) {}

SourceId CellStreamer::addSource(mref<StreamingSource> source_) {
	const auto id = static_cast<SourceId>(_nextSource++);
	_sources.insert_or_assign(id, SourceEntry { ::hg::move(source_), None });
	return id;
}

void CellStreamer::updateSource(const SourceId id_, ref<const math::WorldPosition> position_) {
	const auto it = _sources.find(id_);
	if (it != _sources.end()) {
		it->second.source.position = position_;
	}
}

void CellStreamer::removeSource(const SourceId id_) {
	_sources.erase(id_);
}

void CellStreamer::pin(const CellKey key_) {
	_pinned.insert(key_);
}

void CellStreamer::unpin(const CellKey key_) {
	_pinned.erase(key_);
}

void CellStreamer::setBackend(ref<CellBackend> backend_) {
	/* Loaded or unloading slots would stay bound to the old backend. */
	for (const auto& [key, slot] : _slots) {
		const auto state = _entries[static_cast<u32>(slot)].state;
		::hg::assertrt(state == CellState::eUnloaded || state == CellState::eRequested || state == CellState::eLoading);
	}
	cancelInFlight();
	_backend = std::addressof(backend_);
}

void CellStreamer::cancelInFlight() {
	/* In-flight loads belong to the current backend; cancel them there so no slot outlives its backend. */
	auto pending = Vector<CellKey> {};
	for (const auto& [key, slot] : _slots) {
		auto& entry = _entries[static_cast<u32>(slot)];
		if (entry.state == CellState::eLoading) {
			_backend->cancelLoad(slot);
			_bytesInFlight -= entry.requestBytes;
			entry.requestBytes = 0uLL;
		}
		if (entry.state == CellState::eLoading || entry.state == CellState::eRequested) {
			pending.push_back(key);
		}
	}
	for (const auto& key : pending) {
		const auto it = _slots.find(key);
		if (_entries[static_cast<u32>(it->second)].indexed) {
			_index->setResident(key, false);
		}
		_freeSlots.push_back(it->second);
		_slots.erase(it);
	}
}

void CellStreamer::resetFailure(const CellKey key_) {
	_failed.erase(key_);
}

CellState CellStreamer::state(const CellKey key_) const noexcept {
	const auto it = _slots.find(key_);
	return it == _slots.end() ? CellState::eUnloaded : _entries[static_cast<u32>(it->second)].state;
}

CellFlags CellStreamer::flags(const CellKey key_) const noexcept {
	CellFlags out {};
	const auto it = _slots.find(key_);
	if (it != _slots.end()) {
		out = _entries[static_cast<u32>(it->second)].flags;
	}
	if (_pinned.contains(key_)) {
		out |= CellFlag::ePinned;
	}
	if (_failed.contains(key_)) {
		out |= CellFlag::eFailed;
	}
	return out;
}

ref<const StreamStats> CellStreamer::stats() const noexcept {
	return _stats;
}

ref<const StreamingBudgets> CellStreamer::budgets() const noexcept {
	return _budgets;
}

void CellStreamer::step() {

	const auto start = _clock->now();
	const auto entryOf = [this](const ResidentSlot slot_) -> ref<ResidentEntry> { return _entries[static_cast<u32>(slot_)]; };
	const auto overBudget = [&]() { return _clock->now() - start >= _budgets.activationBudget; };

	/* Completions */
	_backend->drainCompleted(
		[&](const ResidentSlot slot_, const bool ok_, const u64 bytes_) {
			auto& entry = entryOf(slot_);
			if (entry.state != CellState::eLoading) {
				return;
			}

			_bytesInFlight -= entry.requestBytes;
			entry.requestBytes = 0uLL;
			if (ok_) {
				entry.state = CellState::eLoadedInactive;
				entry.bytes = bytes_;
				entry.stepsResident = 0u;
				_residentBytes += bytes_;
				entry.counted = true;
				return;
			}

			_sink->emit(
				diag::Diagnostic::error(
					codes::wld("cell-load-failed"),
					std::format("cell ({}, {}) failed to load", entry.key.coord.x, entry.key.coord.z)
				)
			);
			_failed.insert(entry.key);
			entry.state = CellState::eUnloading;
		}
	);

	/* Reads finished: free the byte charge, the cell stays loading (and counted) until its assets are ready. */
	_backend->drainReadsDone(
		[&](const ResidentSlot slot_) {
			auto& entry = entryOf(slot_);
			if (entry.state == CellState::eLoading) {

				_bytesInFlight -= entry.requestBytes;

				entry.requestBytes = 0uLL;

			}

		}
	);

	/* Wants */
	auto wants = DenseMap<CellKey, Want> {};
	for (auto& [id, sourceEntry] : _sources) {
		const auto& source = sourceEntry.source;
		const auto layer = _picker.current(source.position, sourceEntry.layer);
		sourceEntry.layer = Some(layer);

		const auto reach = std::max(source.loadRadius, source.activeRadius) + _budgets.streamMargin;
		_picker.pick(
			source.position,
			layer,
			reach,
			*_index,
			[&](const CellKey key_, const f64 distance_) {
				auto& want = wants[key_];
				const auto candidate = Want { source.priorityClass, distance_ };
				if (before(candidate, want)) {
					want.priorityClass = candidate.priorityClass;
					want.distance = candidate.distance;
					want.nearest = std::addressof(source.position);
				}

				want.load = want.load || distance_ <= source.loadRadius;
				if (source.target == StreamTarget::eActive) {
					want.active = want.active || distance_ <= source.activeRadius;
					want.keepActive = want.keepActive || distance_ <= source.activeRadius + _budgets.streamMargin;
				}
			}
		);
	}

	auto pinnedOrigins = Vector<math::WorldPosition> {};
	pinnedOrigins.reserve(_pinned.size());
	for (const auto& key : _pinned) {
		if (not _manifest->row(key).has_value()) {
			continue;
		}

		auto& want = wants[key];
		want.priorityClass = 0u;
		want.distance = 0.0;
		want.load = want.active = want.keepActive = true;
		if (want.nearest == nullptr) {
			pinnedOrigins.push_back(cellOrigin(key.coord, _manifest->leafSize()));
			want.nearest = std::addressof(pinnedOrigins.back());
		}
	}

	/* Transitions */
	auto dropped = Vector<CellKey> {};
	for (const auto& [key, slot] : _slots) {
		auto& entry = entryOf(slot);
		const auto found = wants.find(key);
		const auto keepLoad = found != wants.end();
		const auto wantActive = keepLoad && found->second.active;
		const auto keepActive = keepLoad && found->second.keepActive;
		const auto settled = entry.stepsResident >= _budgets.minResidentSteps;

		if (isResident(entry.state)) {
			++entry.stepsResident;
		}

		switch (entry.state) {
			case CellState::eRequested: {
				if (not keepLoad) {
					dropped.push_back(key);
				}
				break;
			}
			case CellState::eLoading: {
				if (not keepLoad) {
					_backend->cancelLoad(slot);
					_bytesInFlight -= entry.requestBytes;
					entry.requestBytes = 0uLL;
					entry.state = CellState::eUnloading;
				}
				break;
			}
			case CellState::eLoadedInactive: {
				if (wantActive) {
					entry.state = CellState::eActivating;
				} else if (not keepLoad && settled) {
					entry.state = CellState::eUnloading;
				}
				break;
			}
			case CellState::eActivating: {
				if (not keepActive) {
					entry.state = CellState::eDeactivating;
				}
				break;
			}
			case CellState::eActive: {
				if (not keepActive && settled) {
					entry.state = CellState::eDeactivating;
				}
				break;
			}
			case CellState::eDeactivating: {
				if (wantActive) {
					entry.state = CellState::eActivating;
				}
				break;
			}
			default: {}
		}
	}

	const auto freeSlot = [&](const CellKey key_) {
		const auto it = _slots.find(key_);
		auto& entry = entryOf(it->second);
		if (entry.indexed) {
			_index->setResident(key_, false);
		}
		_freeSlots.push_back(it->second);
		_slots.erase(it);
	};

	for (const auto& key : dropped) {
		freeSlot(key);
	}

	/* Eviction: over residentBytesBudget the lowest-priority settled LoadedInactive cells unload first. */
	if (_residentBytes > _budgets.residentBytesBudget) {
		auto inactive = Vector<std::pair<CellKey, ResidentSlot>> {};
		for (const auto& [key, slot] : _slots) {
			const auto& entry = entryOf(slot);
			if (entry.state == CellState::eLoadedInactive && entry.stepsResident >= _budgets.minResidentSteps) {
				inactive.emplace_back(key, slot);
			}
		}

		const auto rank = [&](const CellKey key_) {
			const auto found = wants.find(key_);
			return found != wants.end() ? found->second : Want {};
		};
		std::ranges::sort(inactive, [&](const auto& l_, const auto& r_) { return before(rank(r_.first), rank(l_.first)); });

		auto projected = _residentBytes;
		for (const auto& [key, slot] : inactive) {
			if (projected <= _budgets.residentBytesBudget) {
				break;
			}
			entryOf(slot).state = CellState::eUnloading;
			projected -= entryOf(slot).bytes;
		}
	}

	/* Requests */
	for (const auto& [key, want] : wants) {
		if (not want.load || _slots.contains(key) || _failed.contains(key) || not _manifest->row(key).has_value()) {
			continue;
		}

		auto slot = ResidentSlot {};
		if (_freeSlots.empty()) {
			slot = static_cast<ResidentSlot>(_entries.size());
			_entries.push_back(ResidentEntry { key });
		} else {
			slot = _freeSlots.back();
			_freeSlots.pop_back();
			entryOf(slot) = ResidentEntry { key };
		}
		_slots.insert_or_assign(key, slot);
	}

	auto requested = Vector<std::pair<CellKey, ResidentSlot>> {};
	auto loading = 0u;
	auto admitted = 0u;
	for (const auto& [key, slot] : _slots) {
		const auto state = entryOf(slot).state;
		loading += state == CellState::eLoading ? 1u : 0u;
		admitted += state != CellState::eRequested ? 1u : 0u;
		if (state == CellState::eRequested) {
			requested.emplace_back(key, slot);
		}
	}

	std::ranges::sort(
		requested,
		[&](const auto& l_, const auto& r_) { return before(wants.at(l_.first), wants.at(r_.first)); }
	);

	for (const auto& [key, slot] : requested) {
		const auto row = _manifest->row(key).value();
		if (
			loading >= _budgets.maxCellRequests ||
			admitted >= _budgets.maxResidentCells ||
			_residentBytes >= _budgets.residentBytesBudget ||
			(_bytesInFlight != 0uLL && _bytesInFlight + std::min(row.packageBytes, cellIoRequestMaxBytes) > _budgets.cellBytesInFlight)
		) {
			break;
		}

		const auto focus = *wants.at(key).nearest - cellOrigin(key.coord, _manifest->leafSize());
		if (not _backend->beginLoad(
			key,
			slot,
			row,
			math::vec3 { static_cast<f32>(focus.x), static_cast<f32>(focus.y), static_cast<f32>(focus.z) }
		)) {
			break;
		}

		auto& entry = entryOf(slot);
		entry.state = CellState::eLoading;
		entry.requestBytes = std::min(row.packageBytes, cellIoRequestMaxBytes);
		_bytesInFlight += entry.requestBytes;
		++loading;
		++admitted;
	}

	/* Activation */
	auto activating = Vector<std::pair<CellKey, ResidentSlot>> {};
	for (const auto& [key, slot] : _slots) {
		if (entryOf(slot).state == CellState::eActivating) {
			activating.emplace_back(key, slot);
		}
	}

	std::ranges::sort(
		activating,
		[&](const auto& l_, const auto& r_) { return before(wants.at(l_.first), wants.at(r_.first)); }
	);

	auto groups = 0u;
	for (const auto& [key, slot] : activating) {
		while (not overBudget()) {
			const auto outcome = _backend->activateNextGroup(slot, *wants.at(key).nearest);
			if (outcome == GroupOutcome::eNone) {
				auto& active = entryOf(slot);
				active.state = CellState::eActive;
				if (active.counted) {
					_residentBytes -= active.bytes;
					active.counted = false;
				}
				break;
			}

			++groups;
			if (outcome == GroupOutcome::eRejected) {
				entryOf(slot).flags |= CellFlag::ePartial;
				_sink->emit(
					diag::Diagnostic::warning(
						codes::wld("cell-group-rejected"),
						std::format("cell ({}, {}) rejected an activation group", key.coord.x, key.coord.z)
					)
				);
			}
		}

		if (overBudget()) {
			break;
		}
	}

	/* Destruction; at least one call per step so teardown always progresses. */
	auto first = true;
	for (const auto& [key, slot] : _slots) {
		auto& entry = entryOf(slot);
		if (entry.state != CellState::eDeactivating || (not first && overBudget())) {
			continue;
		}

		first = false;
		if (_backend->destroyNextMembers(slot, _budgets.groupMaxActors)) {
			entry.state = CellState::eUnloading;
		}
	}

	/* Release */
	auto released = Vector<CellKey> {};
	for (const auto& [key, slot] : _slots) {
		auto& entry = entryOf(slot);
		if (entry.state == CellState::eUnloading && _backend->release(slot)) {
			if (entry.counted) {
				_residentBytes -= entry.bytes;
			}
			released.push_back(key);
		}
	}

	for (const auto& key : released) {
		freeSlot(key);
	}

	/* Index and stats */
	_stats = StreamStats {};
	for (const auto& [key, slot] : _slots) {
		auto& entry = entryOf(slot);
		const auto resident = isResident(entry.state);
		if (resident != entry.indexed) {
			_index->setResident(key, resident);
			entry.indexed = resident;
		}
		++_stats.perState[static_cast<u8>(entry.state)];
	}

	_stats.bytesInFlight = _bytesInFlight;
	_stats.residentBytes = _residentBytes;
	_stats.groupsThisStep = groups;
	_stats.stageTime = _clock->now() - start;
}

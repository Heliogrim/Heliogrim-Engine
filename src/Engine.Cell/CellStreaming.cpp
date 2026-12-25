module;
#include <Engine.Common/__macro.hpp>

module Engine.Cell;

import Engine.ACS;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Logging;
import Engine.Scene;

using namespace hg::engine::cell;
using namespace hg;

namespace {
	struct Crossing {
		nmpt<Actor> actor;
		engine::acs::Uid uid;
		CellKey from;
		CellKey to;
	};

	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept;

	[[nodiscard]] engine::acs::Uid uidOf(ref<const Actor> actor_);

	/**
	 * The position of the actor's hierarchy root; children follow it.
	 */
	[[nodiscard]] Opt<math::WorldPosition> rootPositionOf(ref<const Actor> actor_);

	/**
	 * How far `position_` lies outside the cell at `coord_` along x or z; negative inside.
	 */
	[[nodiscard]] f64 pastBorder(ref<const math::WorldPosition> position_, const CellCoord coord_, const f64 leaf_);
}

// Members of declarations that stay attached to the global module.
extern "C++" {
	CellStreaming::CellStreaming(ref<core::Universe> universe_, mref<CellManifest> manifest_) :
		_universe(std::addressof(universe_)),
		_manifest(::hg::move(manifest_)),
		_index(CellIndex::build(_manifest)),
		_streamer(_manifest, _index, _nullBackend, _clock, StreamingBudgets {}, _sink) {
		publishManifest();
	}

	CellStreaming::~CellStreaming() {
		destroyAllMembers();
		/* Resident cells may remain at teardown, so only cancel in-flight loads instead of swapping the backend. */
		_streamer.cancelInFlight();
	}

	void CellStreaming::step() {
		applyPinRequests();
		_streamer.step();
		diag::logDiagnostics(_sink.take());

		destroyDeactivatedMembers();
		landEditorMoves();
		passOwnership();
		publishSnapshot();
	}

	void CellStreaming::setManifest(mref<CellManifest> manifest_) {
		// shortcut: level cell sets are rebuilt wholesale, Task 13 (level-as-cell-set) reconciles members of moved or dropped rows
		if (not _streamer.empty()) {
			::hg::panic("CellStreaming::setManifest while cells are resident");
		}

		_streamer.resetFailures();
		_levelCells.clear();
		_manifest = ::hg::move(manifest_);
		_index = CellIndex::build(_manifest);
		publishManifest();

		for (const auto& level : _universe->getLevels()) {
			adoptLevel(*level.operator->());
		}
	}

	void CellStreaming::setBackend(ref<CellBackend> backend_) {
		_streamer.setBackend(backend_);
	}

	void CellStreaming::onOwnershipChange(const Membership::ChangeFn fn_) {
		_membership.forEachChange(fn_);
	}

	void CellStreaming::adoptLevel(ref<core::Level> level_) {
		auto cells = DenseSet<CellKey> {};
		for (const auto& [key, row] : _manifest.rows()) {
			if (row.level == level_.guid()) {
				cells.insert(key);
			}
		}
		_levelCells.insert_or_assign(static_cast<ref<const Guid>>(level_.guid()), ::hg::move(cells));
	}

	void CellStreaming::destroyLevelMembers(ref<const core::Level> level_) {
		auto doomed = Vector<ptr<Actor>> {};
		for (const auto& [key, cell] : _members) {
			for (auto* const actor : cell.actors) {
				if (actor->getLevel().address() == std::addressof(level_)) {
					doomed.push_back(actor);
				}
			}
		}
		for (auto* const actor : doomed) {
			std::ignore = destroyMember(actor);
		}
		_levelCells.erase(static_cast<ref<const Guid>>(level_.guid()));
	}

	SourceId CellStreaming::addSource(mref<StreamingSource> source_) {
		return _streamer.addSource(::hg::move(source_));
	}

	void CellStreaming::updateSource(const SourceId id_, ref<const math::WorldPosition> position_) {
		_streamer.updateSource(id_, position_);
	}

	void CellStreaming::removeSource(const SourceId id_) {
		_streamer.removeSource(id_);
	}

	void CellStreaming::pin(const CellKey key_) {
		concurrent::SpinLock lock { _shareMtx };
		_pinRequests.emplace_back(key_, true);
	}

	void CellStreaming::unpin(const CellKey key_) {
		concurrent::SpinLock lock { _shareMtx };
		_pinRequests.emplace_back(key_, false);
	}

	ptr<Actor> CellStreaming::addMember(const CellKey key_, mref<VolatileActor<>> actor_) {
		auto* const owner = levelOf(key_);
		if (owner == nullptr) {
			return nullptr;
		}

		const auto known = _members.find(key_);
		auto hint = known != _members.end() ? known->second.hint : engine::acs::volatileDomain;
		// `hint` is only a hint; the registry frees emptied domains.
		if (hint == engine::acs::volatileDomain || not actorRegistry().hasDomain(hint)) {
			hint = actorRegistry().acquireDomain();
		}
		if (hint == engine::acs::volatileDomain) {
			// Every domain id is taken: the actor is destroyed with the parameter.
			IM_CORE_ERROR("CellStreaming cannot mount a cell member: no handle domain is left.");
			return nullptr;
		}

		auto& cell = _members[key_];
		cell.hint = hint;

		auto* actor = actorRegistry().moveActor(actor_.get(), cell.hint);
		if (actorRegistry().handleOf(*actor).domain() != cell.hint) {
			// Domain full: the actor is destroyed with the parameter.
			return nullptr;
		}

		std::ignore = actor_.release();

		cell.actors.emplace(actor);
		cell.wasLive = cell.wasLive || isLive(_streamer.state(key_));
		_membership.enter(actorRegistry().handleOf(*actor).uid(), key_);
		actor->setOwnerLevel(Some(*owner));

		const auto ctx = _universe->getScene()->registerContext();
		actor->registerComponents(*_universe, *ctx.get());
		return actor;
	}

	bool CellStreaming::destroyMember(const nmpt<Actor> actor_) {
		const auto uid = uidOf(*actor_);
		const auto owner = _membership.cellOf(uid);
		if (not owner.has_value()) {
			return false;
		}

		const auto attachedTo = actor_->getUniverse();
		if (attachedTo != None) {
			actor_->unregisterComponents(*attachedTo->getScene()->registerContext());
		}

		_members.at(owner.value()).actors.erase(actor_.get());
		_membership.leave(uid);
		actor_->setOwnerLevel(None);

		VolatileActor<>::destroy(actor_.get());
		return true;
	}

	EditorMove CellStreaming::moveMemberForEditor(const nmpt<Actor> actor_, const CellKey to_) {
		const auto uid = uidOf(*actor_);
		const auto from = _membership.cellOf(uid);
		if (not from.has_value()) {
			return EditorMove::eRejected;
		}

		if (from.value() == to_) {
			return EditorMove::eMoved;
		}

		if (not fitsCell(*actor_, to_)) {
			return EditorMove::eRejected;
		}

		if (_streamer.state(to_) != CellState::eActive) {
			// Pinned until active; a target without a manifest row becomes an empty active cell (ruling S-12).
			_streamer.await(to_);
			std::erase_if(_pendingMoves, [&](const auto& move_) { return move_.uid == uid; });
			_pendingMoves.push_back(PendingMove { uid, actor_, to_ });
			/* The editor already changed the actor, so its cell must not unload while the move waits. */
			_streamer.hold(from.value());
			return EditorMove::ePending;
		}

		rehome(actor_, uid, from.value(), to_);
		markDirty(from.value());
		markDirty(to_);
		return EditorMove::eMoved;
	}

	Opt<CellKey> CellStreaming::cellOf(ref<const Actor> actor_) const {
		return _membership.cellOf(uidOf(actor_));
	}

	std::span<const owner_ptr<Actor>> CellStreaming::members(const CellKey key_) const noexcept {
		const auto it = _members.find(key_);
		return it != _members.end() ? std::span { it->second.actors.values() } : std::span<const owner_ptr<Actor>> {};
	}

	engine::acs::DomainId CellStreaming::hintOf(const CellKey key_) const noexcept {
		const auto it = _members.find(key_);
		return it != _members.end() ? it->second.hint : engine::acs::volatileDomain;
	}

	ref<const Membership> CellStreaming::membership() const noexcept {
		return _membership;
	}

	ref<const DenseSet<CellKey>> CellStreaming::dirty() const noexcept {
		return _dirty;
	}

	ref<const DenseSet<CellKey>> CellStreaming::cellsOf(ref<const core::Level> level_) const noexcept {
		static const auto none = DenseSet<CellKey> {};
		const auto iter = _levelCells.find(static_cast<ref<const Guid>>(level_.guid()));
		return iter != _levelCells.end() ? iter->second : none;
	}

	f64 CellStreaming::leafSize() const noexcept {
		return _manifest.leafSize();
	}

	ref<const CellIndex> CellStreaming::index() const noexcept {
		return _index;
	}

	ref<const CellManifest> CellStreaming::manifest() const noexcept {
		return _manifest;
	}

	ref<CellStreamer> CellStreaming::streamer() noexcept {
		return _streamer;
	}

	CellState CellStreaming::state(const CellKey key_) const noexcept {
		return _streamer.state(key_);
	}

	SharedPtr<const Vector<CellSnapshot>> CellStreaming::snapshot() const {
		concurrent::SpinLock lock { _shareMtx };
		return _snapshot;
	}

	StreamStats CellStreaming::statsSnapshot() const {
		concurrent::SpinLock lock { _shareMtx };
		return _statsSnapshot;
	}

	SharedPtr<const Vector<LayerDesc>> CellStreaming::layersSnapshot() const {
		return ::hg::withLock(_shareMtx, [this] { return _layersSnapshot; });
	}

	f64 CellStreaming::leafSizeSnapshot() const {
		return ::hg::withLock(_shareMtx, [this] { return _leafSizeSnapshot; });
	}

	void CellStreaming::applyPinRequests() {
		auto requests = Vector<std::pair<CellKey, bool>> {};
		::hg::withLock(_shareMtx, [&] { requests.swap(_pinRequests); });
		for (const auto& [key, pinned] : requests) {
			if (pinned) {
				_streamer.pin(key);

			} else {
				_streamer.unpin(key);
			}
		}
	}

	void CellStreaming::destroyDeactivatedMembers() {
		// shortcut: a second destruction path beside the backend's destroyNextMembers, unbudgeted and after release; gate 8b (backend owns member destruction)
		auto doomed = Vector<ptr<Actor>> {};
		for (auto& [key, cell] : _members) {
			const auto live = isLive(_streamer.state(key));
			if (not live && cell.wasLive) {
				for (auto* const actor : cell.actors) {
					doomed.push_back(actor);
				}
			}
			cell.wasLive = live;
		}
		for (auto* const actor : doomed) {
			std::ignore = destroyMember(actor);
		}
	}

	void CellStreaming::landEditorMoves() {
		/* Awaited targets of moves that land or drop are released unless another move still waits for them. */
		auto targets = DenseSet<CellKey> {};
		for (const auto& move : _pendingMoves) {
			targets.insert(move.to);
		}

		auto waiting = Vector<PendingMove> {};
		for (const auto& move : _pendingMoves) {
			const auto from = _membership.cellOf(move.uid);
			if (not from.has_value()) {
				continue;
			}

			if (_streamer.state(move.to) != CellState::eActive) {
				waiting.push_back(move);
				continue;
			}

			if (not fitsCell(*move.actor, move.to)) {
				// Moved away while waiting: dropped, else the next ownership pass would undo it.
				continue;
			}

			rehome(move.actor, move.uid, from.value(), move.to);
			markDirty(from.value());
			markDirty(move.to);
		}
		_pendingMoves = ::hg::move(waiting);

		for (const auto& move : _pendingMoves) {
			targets.erase(move.to);
		}
		for (const auto& target : targets) {
			_streamer.stopAwaiting(target);
		}
	}

	void CellStreaming::passOwnership() {
		const auto leaf = _manifest.leafSize();
		const auto picker = LayerPicker { _manifest };

		auto crossings = Vector<Crossing> {};
		for (const auto& [key, cell] : _members) {
			if (_streamer.state(key) != CellState::eActive) {
				continue;
			}

			for (auto* const actor : cell.actors) {
				const auto found = rootPositionOf(*actor);
				if (not found.has_value()) {
					continue;
				}

				const auto& position = found.value();
				if (pastBorder(position, key.coord, leaf) <= ownershipMargin) {
					continue;
				}

				const auto to = CellKey { cell::cellOf(position, leaf), picker.current(position, Some(key.layer)) };
				if (to == key || _streamer.state(to) != CellState::eActive) {
					continue;
				}

				crossings.push_back(Crossing { actor, uidOf(*actor), key, to });
			}
		}

		for (const auto& crossing : crossings) {
			// A listener of an earlier crossing may have moved or destroyed this actor.
			const auto current = _membership.cellOf(crossing.uid);
			if (not current.has_value() || current.value() != crossing.from) {
				continue;
			}

			rehome(crossing.actor, crossing.uid, crossing.from, crossing.to);
		}
	}

	void CellStreaming::publishSnapshot() {
		auto build = make_sptr<Vector<CellSnapshot>>();
		build->reserve(_manifest.rows().size());
		for (const auto& [key, row] : _manifest.rows()) {
			build->push_back(
				CellSnapshot {
					.key = key,
					.state = _streamer.state(key),
					.flags = _streamer.flags(key),
					.level = row.level,
					.members = static_cast<u32>(members(key).size()),
					.dirty = _dirty.contains(key)
				}
			);
		}

		/* Swap under the lock, release the previous snapshot after it, so the spin lock never guards an allocation. */
		auto previous = SharedPtr<const Vector<CellSnapshot>> { ::hg::move(build) };
		::hg::withLock(
			_shareMtx,
			[&] {
				_snapshot.swap(previous);
				_statsSnapshot = _streamer.stats();
			}
		);
	}

	void CellStreaming::publishManifest() {
		const auto layers = _manifest.layers();
		auto previous = SharedPtr<const Vector<LayerDesc>> { make_sptr<const Vector<LayerDesc>>(layers.begin(), layers.end()) };
		::hg::withLock(
			_shareMtx,
			[&] {
				_layersSnapshot.swap(previous);
				_leafSizeSnapshot = _manifest.leafSize();
			}
		);
	}

	void CellStreaming::destroyAllMembers() {
		auto all = Vector<ptr<Actor>> {};
		for (const auto& [key, cell] : _members) {
			for (auto* const actor : cell.actors) {
				all.push_back(actor);
			}
		}
		for (auto* const actor : all) {
			std::ignore = destroyMember(actor);
		}
	}

	void CellStreaming::rehome(const nmpt<Actor> actor_, const engine::acs::Uid uid_, const CellKey from_, const CellKey to_) {
		const auto source = _members.find(from_);
		if (source == _members.end()) {
			::hg::panic("CellStreaming::rehome: the source cell has no member set.");
		}

		source->second.actors.erase(actor_.get());
		auto& target = _members[to_];
		target.actors.emplace(actor_.get());
		target.wasLive = target.wasLive || isLive(_streamer.state(to_));

		// shortcut: a target without a manifest row has no level, so the actor keeps its old owner level; gate Task 14 (row-less cells get a level)
		if (auto* const level = levelOf(to_); level != nullptr) {
			actor_->setOwnerLevel(Some(*level));
		}
		_membership.move(actor_, uid_, to_);
	}

	void CellStreaming::markDirty(const CellKey key_) {
		/* Nothing saves yet, so unloading a dirty cell would lose the edit. shortcut: held forever; release on save. */
		_dirty.insert(key_);
		_streamer.hold(key_);
	}

	ptr<engine::core::Level> CellStreaming::levelOf(const CellKey key_) const noexcept {
		const auto row = _manifest.row(key_);
		if (not row.has_value()) {
			return nullptr;
		}

		for (const auto& level : _universe->getLevels()) {
			if (level->guid() == row->level) {
				return level.get();
			}
		}
		return nullptr;
	}

	bool CellStreaming::fitsCell(ref<const Actor> actor_, const CellKey key_) const {
		const auto position = rootPositionOf(actor_);
		return not position.has_value() || pastBorder(position.value(), key_.coord, _manifest.leafSize()) <= ownershipMargin;
	}
}

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept {
		return *engine::ActorModule::get()->getRegistry();
	}

	[[nodiscard]] engine::acs::Uid uidOf(ref<const Actor> actor_) {
		return actorRegistry().handleOf(actor_).uid();
	}

	[[nodiscard]] Opt<math::WorldPosition> rootPositionOf(ref<const Actor> actor_) {
		const auto root = actor_.getRootComponent();
		if (not root.has_value()) {
			return None;
		}

		const auto* const top = root.value().getRootComponent();
		// shortcut: float universe location widened to a world position, exact only within float range; gate S-11 (double-precision hierarchy)
		return Some(math::WorldPosition { math::dvec3 { top->getUniverseLocation().into() } });
	}

	[[nodiscard]] f64 pastBorder(ref<const math::WorldPosition> position_, const CellCoord coord_, const f64 leaf_) {
		const auto centre = cellOrigin(coord_, leaf_).asDouble();
		const auto& p = position_.asDouble();
		return std::max(std::abs(p.x - centre.x), std::abs(p.z - centre.z)) - leaf_ * 0.5;
	}
}

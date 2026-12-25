module;
#include <Engine.Common/__macro.hpp>

module Engine.Cell;

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Logging;
import Engine.Scene;

using namespace hg::engine::cell;
using namespace hg;

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept {
		return *engine::ActorModule::get()->getRegistry();
	}
}

// Members of declarations that stay attached to the global module.
extern "C++" {
	CellStreaming::CellStreaming(ref<core::Universe> universe_, mref<CellManifest> manifest_) :
		_universe(std::addressof(universe_)),
		_manifest(::hg::move(manifest_)),
		_index(CellIndex::build(_manifest)),
		_streamer(_manifest, _index, _nullBackend, _clock, StreamingBudgets {}, _sink) {}

	CellStreaming::~CellStreaming() {
		destroyAllMembers();
		/* Resident cells may remain at teardown, so only cancel in-flight loads instead of swapping the backend. */
		_streamer.cancelInFlight();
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

	void CellStreaming::step() {
		_streamer.step();
		diag::logDiagnostics(_sink.take());
	}

	void CellStreaming::setManifest(mref<CellManifest> manifest_) {
		// shortcut: levels keep a plain cell set rebuilt wholesale, Task 13 (level-as-cell-set) reconciles members of moved or dropped rows
		for (const auto& [key, row] : _manifest.rows()) {
			::hg::assertd(_streamer.state(key) == CellState::eUnloaded);
		}

		_levelCells.clear();
		_manifest = ::hg::move(manifest_);
		_index = CellIndex::build(_manifest);

		for (const auto& level : _universe->getLevels()) {
			adoptLevel(*level.operator->());
		}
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

	ref<const DenseSet<CellKey>> CellStreaming::cellsOf(ref<const core::Level> level_) const noexcept {
		static const auto none = DenseSet<CellKey> {};
		const auto iter = _levelCells.find(static_cast<ref<const Guid>>(level_.guid()));
		return iter != _levelCells.end() ? iter->second : none;
	}

	void CellStreaming::destroyLevelMembers(ref<const core::Level> level_) {
		_levelCells.erase(static_cast<ref<const Guid>>(level_.guid()));
		auto doomed = Vector<ptr<Actor>> {};
		for (const auto& [actor, _] : _owners) {
			if (actor->getLevel().address() == std::addressof(level_)) {
				doomed.push_back(const_cast<ptr<Actor>>(actor));
			}
		}
		for (auto* const actor : doomed) {
			std::ignore = destroyMember(actor);
		}
	}

	void CellStreaming::setBackend(ref<CellBackend> backend_) {
		_streamer.setBackend(backend_);
	}

	CellState CellStreaming::state(const CellKey key_) const noexcept {
		return _streamer.state(key_);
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
		_streamer.pin(key_);
	}

	void CellStreaming::unpin(const CellKey key_) {
		_streamer.unpin(key_);
	}

	ptr<Actor> CellStreaming::addMember(const CellKey key_, mref<VolatileActor<>> actor_) {
		const auto row = _manifest.row(key_);
		if (not row.has_value()) {
			return nullptr;
		}

		auto owner = ptr<core::Level> { nullptr };
		for (const auto& level : _universe->getLevels()) {
			if (level->guid() == row->level) {
				owner = level.get();
				break;
			}
		}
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
		_owners.insert_or_assign(actor, key_);
		actor->setOwnerLevel(Some(*owner));

		const auto ctx = _universe->getScene()->registerContext();
		actor->registerComponents(*_universe, *ctx.get());
		return actor;
	}

	bool CellStreaming::destroyMember(const nmpt<Actor> actor_) {
		const auto owner = _owners.find(actor_.get());
		if (owner == _owners.end()) {
			return false;
		}

		const auto attachedTo = actor_->getUniverse();
		if (attachedTo != None) {
			actor_->unregisterComponents(*attachedTo->getScene()->registerContext());
		}

		_members.at(owner->second).actors.erase(actor_.get());
		_owners.erase(owner);
		actor_->setOwnerLevel(None);

		VolatileActor<>::destroy(actor_.get());
		return true;
	}

	Opt<CellKey> CellStreaming::cellOf(ref<const Actor> actor_) const noexcept {
		const auto it = _owners.find(std::addressof(actor_));
		if (it == _owners.end()) {
			return None;
		}
		return it->second;
	}

	std::span<const owner_ptr<Actor>> CellStreaming::members(const CellKey key_) const noexcept {
		const auto it = _members.find(key_);
		return it != _members.end() ? std::span { it->second.actors.values() } : std::span<const owner_ptr<Actor>> {};
	}

	engine::acs::DomainId CellStreaming::hintOf(const CellKey key_) const noexcept {
		const auto it = _members.find(key_);
		return it != _members.end() ? it->second.hint : engine::acs::volatileDomain;
	}

	void CellStreaming::destroyAllMembers() {
		auto all = Vector<ptr<Actor>> {};
		for (const auto& [actor, _] : _owners) {
			all.push_back(const_cast<ptr<Actor>>(actor));
		}
		for (auto* const actor : all) {
			std::ignore = destroyMember(actor);
		}
	}
}

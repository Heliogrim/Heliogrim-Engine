#include "Registry.hpp"

#include <xmmintrin.h>
#include <Engine.Common/__macro.hpp>

#include "Actor/Actor.hpp"
#include "Actor/ActorInitializer.hpp"
#include "Actor/Class/ActorClass.hpp"
#include "Handle/Epoch.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	// Components opened ahead of the visited one.
	constexpr u32 prefetchDistance = 12u;

	[[nodiscard]] ptr<Actor> actorAt(const ptr<std::byte> slot_, ref<const ActorClass> class_) noexcept;

	void prefetch(ref<const HierarchyComponent> component_) noexcept;

	/** Of an actor's components with a newer number only the first one visits the actor. */
	[[nodiscard]] bool leadsChange(ref<const HierarchyComponent> component_, const ChangeNumber seen_, const ChangeNumber now_) noexcept;

	// `changed_` is scratch, kept by the caller so that visiting an actor does not allocate.
	// A template, because the entry type is private to the cursor.
	template <typename Changed_>
	void visitChanged(
		ref<const Actor> actor_,
		ref<const NumberStore> numbers_,
		const ChangeReaderId reader_,
		const ChangeNumber seen_,
		const ChangeNumber now_,
		ref<Vector<Changed_>> changed_,
		const FnRef<void(ref<HierarchyComponent>, ChangeKinds)> fn_
	);
}

Registry::Registry() :
	_pools(),
	_actorPools(),
	_housekeeping(*this) {}

Registry::~Registry() {
	_housekeeping.commit();

	// The registry owns its handle domains; release each strictly (the spare included), live actors are a bug.
	Vector<DomainId> ids {};
	for (const auto& [id, domain] : _domains) {
		ids.emplace_back(id);
	}
	for (const auto id : ids) {
		releaseDomain(id);
	}
	_housekeeping.commit();
}

void Registry::removeActorComponent(ref<const ComponentGuid> guid_, ref<const ComponentTypeId> typeId_) {
	// Pools are keyed by static type id, but a type without its own meta class reports its base's id; find the owner.
	if (const auto where = _pools.find(typeId_); where != _pools.end() && where->second->get(guid_) != nullptr) {
		where->second->erase(guid_);
		return;
	}

	for (const auto& [id, pool] : _pools) {
		if (pool->get(guid_) != nullptr) {
			pool->erase(guid_);
			return;
		}
	}

	::hg::assertd(false && "released component is not held by any pool of this registry");
}

void Registry::releaseActorComponent(mref<VolatileComponent<>> component_) {
	_housekeeping.storePendingRelease(::hg::move(component_));
}

ptr<Actor> Registry::createActor(
	const DomainId domain_,
	const ptr<const MetaClass> actorClass_,
	ref<const ActorInitializer> initializer_
) {

	const auto guid = generate_actor_guid();
	hackActorInit(initializer_, guid);

	/**/

	auto* const pool { _actorPools.at(actorClass_->typeId()) };
	pool->insert(guid, initializer_);

	/**/

	auto* actor { static_cast<ptr<Actor>>(pool->get(guid)) };
	actor->unsafe_set_guid(guid);

	::hg::assertd(actor->getMetaClass<>() == actorClass_);

	if (not bindKey(actor, domain_)) {
		pool->erase(guid);
		return nullptr;
	}

	/**/

	return actor;
}

ptr<Actor> Registry::createActor(
	const DomainId domain_,
	const ptr<const MetaClass> actorClass_,
	cref<ActorInitializer> initializer_,
	std::nothrow_t
) noexcept {

	const auto guid = generate_actor_guid();
	hackActorInit(initializer_, guid);

	const auto poolIter { _actorPools.find(actorClass_->typeId()) };
	if (poolIter == _actorPools.end()) {
		return nullptr;
	}

	/**/

	auto* const pool { _actorPools.at(actorClass_->typeId()) };
	pool->insert(guid, initializer_);

	/**/

	auto* actor { static_cast<ptr<Actor>>(pool->get(guid)) };
	if (actor == nullptr) {
		return nullptr;
	}

	/**/

	actor->unsafe_set_guid(guid);
	if (not bindKey(actor, domain_)) {
		pool->erase(guid);
		return nullptr;
	}

	/**/

	return actor;
}

ptr<Actor> Registry::createActor(const DomainId domain_, ref<const ActorInitializer> initializer_) noexcept {

	const auto guid = generate_actor_guid();
	hackActorInit(initializer_, guid);

	/**/

	auto* const pool = getOrCreateActorPool<Actor>();
	pool->emplace(guid, initializer_);

	/**/

	auto* actor = pool->get(guid);
	if (actor == nullptr) {
		return nullptr;
	}

	/**/

	actor->unsafe_set_guid(guid);
	if (not bindKey(actor, domain_)) {
		pool->erase(guid);
		return nullptr;
	}

	/**/

	return actor;
}

void Registry::destroyActor(mref<ptr<Actor>> actor_) {
	auto* const pool { _actorPools.at(actor_->getMetaClass()->typeId()) };
	const auto handle = actor_->_handle;
	const auto guid = actor_->guid();

	detachNumbers(*actor_);
	unindexGuid(*actor_);
	if (const auto where = _domains.find(handle.domain()); where != _domains.end()) {
		where->second->handles.release(handle);
	}
	pool->erase(guid);
	_moved.erase(handle.uid());
	Epoch::bump();

	// Last step: may free the domain.
	freeIfEmpty(handle.domain());
}

bool Registry::contains(ref<const ActorGuid> guid_) const noexcept {
	return _guids.contains(guid_);
}

bool Registry::contains(ref<const ComponentGuid> guid_) const noexcept {
	return std::ranges::any_of(
		_pools,
		[&guid_](const auto& entry_) { return entry_.second != nullptr && entry_.second->get(guid_) != nullptr; }
	);
}

Opt<Handle> Registry::findHandle(ref<const ActorGuid> guid_) const noexcept {
	const auto at = _guids.find(guid_);
	if (at == _guids.end()) {
		return None;
	}

	return SomeVal<Handle>(at->second);
}

void Registry::hackActorInit(cref<ActorInitializer> initializer_, cref<ActorGuid> guid_) const noexcept {
	// Warning: Hotfix - Hack
	const_cast<ref<ActorInitializer>>(initializer_)._guid = guid_;
}

ref<const ChangeClock> Registry::changes() const noexcept {
	return _changes;
}

ChangeNumber Registry::closeChanges() noexcept {
	const auto closed = _changes.advance();
	// After the step: a page whose turn it is must see the number that is open now.
	for (const auto& [id, domain] : _domains) {
		domain->numbers.refresh(_changes.now());
	}
	return closed;
}

ref<TeleportList> Registry::teleports() noexcept {
	return _teleports;
}

ref<const MoveMap> Registry::moved() const noexcept {
	return _moved;
}

u32 Registry::debugMovedCount() const noexcept {
	return static_cast<u32>(_moved.size());
}

ChangeReaderId Registry::addChangeReader(const std::span<const ChangeWish> wishes_) {
	const auto [reader, fresh] = _readers.add(wishes_);
	if (fresh) {
		for (const auto& [id, domain] : _domains) {
			domain->numbers.fill(reader, wishes_);
		}
	}
	return reader;
}

void Registry::removeChangeReader(const ChangeReaderId reader_) noexcept {
	if (_readers.remove(reader_)) {
		// The table let go of its lock: a store is locked before it, never under it.
		for (const auto& [id, domain] : _domains) {
			domain->numbers.drop(reader_);
		}
	}
}

void Registry::forEachChanged(
	ref<ChangeCursor> cursor_,
	const FnRef<void(ref<HierarchyComponent>, ChangeKinds)> fn_
) const {
	const auto now = _changes.now();
	// Further back than the window: everything.
	const auto unread = ChangeNumber { now.value - (changeWindow + 2uLL) };
	const auto seen = cursor_._read ? cursor_._seen : unread;
	std::array<NumberHit, NumberPage::capacity> hits;
	for (const auto& [id, domain] : _domains) {
		if (id == volatileDomain) {
			continue;
		}

		for (u32 page = 0u; page < domain->numbers.pageCount(); ++page) {
			const auto count = domain->numbers.collect(page, seen, now, hits, cursor_._reader);
			for (u32 index = 0u; index < count + prefetchDistance; ++index) {
				if (index < count) {
					prefetch(*hits[index].component);
				}
				if (index < prefetchDistance) {
					continue;
				}

				const auto& hit = hits[index - prefetchDistance];
				if (not hit.shared) {
					fn_(*hit.component, hit.kinds);

				} else if (leadsChange(*hit.component, seen, now)) {
					visitChanged(
						*hit.component->getOwner(),
						domain->numbers,
						cursor_._reader,
						seen,
						now,
						cursor_._family,
						fn_
					);
				}
			}
		}
	}

	// The last closed number: what is written from now on stays new.
	cursor_._read = true;
	cursor_.skipTo(ChangeNumber { now.value - 1uLL });
}

ref<Housekeeping> Registry::housekeeping() noexcept {
	return _housekeeping;
}

ref<RelocationBarrier> Registry::relocation() noexcept {
	return _relocation;
}

Opt<MoveRequest> Registry::debugMoveRequest(const DomainId domain_, const ptr<const ActorClass> class_, const u32 chunk_) {
	// region() is the non-creating lookup; the region itself is owned by this non-const registry.
	auto* const found = const_cast<ptr<ClusterRegion>>(region(domain_, class_));
	if (found == nullptr) {
		return None;
	}

	return SomeVal<MoveRequest>(found, chunk_, class_->ops().relocate, class_->desc().stride);
}

u32 Registry::debugLiveEntries(const DomainId domain_) const noexcept {
	const auto where = _domains.find(domain_);
	return where != _domains.end() ? where->second->handles.liveCount() : 0u;
}

void Registry::debugDestroyLive(const DomainId domain_) {
	const auto where = _domains.find(domain_);
	if (where == _domains.end()) {
		return;
	}

	Vector<ptr<Actor>> live {};
	where->second->handles.forEachLive([&live](Handle, const ptr<Actor> address_) { live.emplace_back(address_); });
	for (auto actor : live) {
		if (actor->getArchetype() != nullptr) {
			destroyArchetypeActor(actor);
		} else {
			destroyActor(::hg::move(actor));
		}
	}
}

void Registry::housekeep(const FnRef<void(ref<const RelocationTable>)> relocate_) {
	// Moves first: reclaim() frees empty chunks and shifts the chunk indices queued requests refer to.
	const auto tables = _relocation.apply();
	const bool reclaimed = _housekeeping.commit();
	for (const auto& table : tables) {
		relocate_(table);
	}
	// Reclaimed slots may be reused and moved ones were rebound in place; either way cached refs must re-resolve.
	if (reclaimed || not tables.empty()) {
		Epoch::bump();
	}
}

void Registry::debugStartChangesAt(const ChangeNumber number_) noexcept {
	const auto before = _changes.now();
	_changes.debugStartAt(number_);
	for (const auto& [id, domain] : _domains) {
		domain->numbers.refreshAll(before, _changes.now());
	}
}

/* Archetype Clusters */

namespace {
	[[nodiscard]] std::byte* slotOf(cref<Actor> actor_, cref<ActorClass> class_) noexcept {
		return const_cast<std::byte*>(reinterpret_cast<const std::byte*>(&actor_)) - class_.desc().actorOffset;
	}

	[[nodiscard]] ptr<Actor> actorAt(const ptr<std::byte> slot_, ref<const ActorClass> class_) noexcept {
		// See the shortcut in ArchetypeDefinition: the Actor base sits at offset 0 of the archetype type.
		return std::launder(reinterpret_cast<ptr<Actor>>(slot_ + class_.desc().actorOffset));
	}

	void prefetch(ref<const HierarchyComponent> component_) noexcept {
		const auto* const bytes = reinterpret_cast<ptr<const char>>(&component_);
		for (auto line = 0uLL; line < 4uLL; ++line) {
			_mm_prefetch(bytes + line * 64uLL, _MM_HINT_T0);
		}
	}

	bool leadsChange(
		ref<const HierarchyComponent> component_,
		const ChangeNumber seen_,
		const ChangeNumber now_
	) noexcept {
		for (const auto* const at : component_.getOwner()->getComponents()) {
			if (not NumberStore::hasPlace(*at)) {
				continue;
			}

			if (isNewer(at->transformChanged(), seen_, now_) || isNewer(at->renderChanged(), seen_, now_)) {
				return at == &component_;
			}
		}
		return false;
	}

	template <typename Changed_>
	void visitChanged(
		ref<const Actor> actor_,
		ref<const NumberStore> numbers_,
		const ChangeReaderId reader_,
		const ChangeNumber seen_,
		const ChangeNumber now_,
		ref<Vector<Changed_>> changed_,
		const FnRef<void(ref<HierarchyComponent>, ChangeKinds)> fn_
	) {
		changed_.clear();
		for (auto* const component : actor_.getComponents()) {
			ChangeKinds kinds {
				.transform = false,
				.render = NumberStore::hasPlace(*component) && isNewer(component->renderChanged(), seen_, now_)
			};
			auto depth = 0u;
			for (ptr<const HierarchyComponent> at = component; at != nullptr; at = at->getParentComponent()) {
				kinds.transform |= NumberStore::hasPlace(*at) && isNewer(at->transformChanged(), seen_, now_);
				++depth;
			}

			const auto wanted = numbers_.wantedBy(reader_, *component);
			kinds.transform &= wanted.transform;
			kinds.render &= wanted.render;
			if (kinds.transform || kinds.render) {
				changed_.emplace_back(depth, component, kinds);
			}
		}

		// An archetype actor lists parents first, the component set of a dynamic actor has no order.
		if (actor_.getArchetype() == nullptr) {
			std::ranges::sort(changed_, {}, &Changed_::depth);
		}

		for (const auto& entry : changed_) {
			fn_(*entry.component, entry.kinds);
		}
	}
}

Registry::SlotLocation Registry::locate(cref<Actor> actor_) const {
	const auto* const actorClass = actor_.getArchetype();
	if (actorClass == nullptr) {
		return SlotLocation { nullptr, nullptr, nullptr, Handle {} };
	}

	auto* const slot = slotOf(actor_, *actorClass);
	const auto domain = _domains.find(actor_._handle.domain());
	if (domain != _domains.end()) {
		const auto region = domain->second->regions.find(actorClass);
		if (region != domain->second->regions.end()) {
			const auto handle = region->second->handleOf(slot);
			if (handle != Handle {}) {
				return SlotLocation { domain->second.get(), region->second.get(), slot, handle };
			}
		}
	}

	return SlotLocation { nullptr, nullptr, slot, Handle {} };
}

ref<Registry::Domain> Registry::domainFor(const DomainId domain_) {
	auto& domain = _domains[domain_];
	if (domain == nullptr) {
		domain = make_uptr<Domain>(domain_, _changes, _readers);
	}
	return *domain;
}

ref<ClusterRegion> Registry::regionFor(const DomainId domain_, const ptr<const ActorClass> class_) {
	auto& domain = domainFor(domain_);

	auto& region = domain.regions[class_];
	if (region == nullptr) {
		region = make_uptr<ClusterRegion>(class_->desc(), domain.handles);
	}

	return *region;
}

void Registry::freeIfEmpty(const DomainId domain_) {
	const auto where = _domains.find(domain_);
	if (domain_ == volatileDomain || where == _domains.end() || where->second->releasing) {
		return;
	}

	// A spare that got occupied again is no spare anymore.
	if (_spare != volatileDomain) {
		if (const auto spare = _domains.find(_spare); spare == _domains.end() || spare->second->handles.liveCount() > 0u) {
			_spare = volatileDomain;
		}
	}

	if (where->second->handles.liveCount() != 0u || domain_ == _spare) {
		return;
	}

	if (_spare == volatileDomain) {
		_spare = domain_;
	} else {
		releaseDomain(domain_);
	}
}

void Registry::forEachSpan(
	const ComponentTag tag_,
	const ptr<const MetaClass> meta_,
	const FnRef<void(std::byte*, u32, u32)> fn_
) const {
	Vector<u32> offsets {};
	for (const auto& [id, domain] : _domains) {
		if (id == volatileDomain) {
			continue;
		}

		for (const auto& [actorClass, region] : domain->regions) {
			offsets.clear();
			const auto types = actorClass->entryTypes();
			for (size_t entry = 0uLL; entry < types.size(); ++entry) {
				if (types[entry].tag == tag_ || (meta_ != nullptr && types[entry].meta->is(meta_->typeId()))) {
					// See the shortcut in ArchetypeDefinition: a base subobject sits at offset 0 of its component.
					offsets.emplace_back(actorClass->entries()[entry].offset);
				}
			}
			if (offsets.empty()) {
				continue;
			}

			region->forEachChunk(
				[&](std::byte* const base_, const u32 count_, const u32 stride_, const u64* const live_) {
					const auto isLive = [live_](const u32 index_) {
						return (live_[index_ / 64u] >> (index_ % 64u)) & 1uLL;
					};
					for (u32 first = 0u; first < count_;) {
						if (not isLive(first)) {
							++first;
							continue;
						}

						auto last = first + 1u;
						while (last < count_ && isLive(last)) {
							++last;
						}
						for (const auto offset : offsets) {
							fn_(base_ + static_cast<size_t>(first) * stride_ + offset, last - first, stride_);
						}
						first = last;
					}
				}
			);
		}
	}
}

bool Registry::reclaimSlots() {
	bool reclaimed = false;
	for (const auto& [id, domain] : _domains) {
		for (const auto& [actorClass, region] : domain->regions) {
			reclaimed = region->reclaim() || reclaimed;
		}
	}
	return reclaimed;
}

void Registry::attachNumbers(ref<Actor> actor_) {
	auto& store = domainFor(actor_._handle.domain()).numbers;
	store.acquire(actor_.getComponents(), actor_._numbers);
	actor_._numbers = &store;
}

void Registry::detachNumbers(ref<Actor> actor_) noexcept {
	if (actor_._numbers == nullptr) {
		return;
	}

	actor_._numbers->release(actor_.getComponents());
	actor_._numbers = nullptr;
}

bool Registry::registerActorClass(const ptr<const ActorClass> class_) noexcept {
	if (class_ == nullptr) {
		return false;
	}

	const auto [where, inserted] = _classes.try_emplace(class_->metaClass()->typeId(), class_);
	return inserted || where->second == class_;
}

Opt<ref<const ActorClass>> Registry::findActorClass(const type_id typeId_) const noexcept {
	const auto where = _classes.find(typeId_);
	if (where == _classes.end()) {
		return None;
	}

	return Some(*where->second);
}

DomainId Registry::acquireDomain() {
	// A level hint may have filled the spare since; then the marker is stale.
	if (_spare != volatileDomain) {
		if (const auto spare = _domains.find(_spare); spare != _domains.end() && spare->second->handles.liveCount() == 0u) {
			return std::exchange(_spare, volatileDomain);
		}
	}
	_spare = volatileDomain;

	const auto domain = engine::acs::acquireDomain();
	_domains.try_emplace(domain, make_uptr<Domain>(domain, _changes, _readers));
	return domain;
}

void Registry::releaseDomain(const DomainId domain_) {
	// The volatile domain lives as long as the registry.
	if (domain_ == volatileDomain) {
		return;
	}

	auto where = _domains.find(domain_);
	if (where != _domains.end() && where->second->handles.liveCount() > 0u) {
		IM_CORE_ERRORF(
			"Releasing domain {} that still holds {} live actors; destroying them.",
			static_cast<u64>(domain_),
			where->second->handles.liveCount()
		);
		::hg::assertd(false && "domain released with live actors");

		// The destroy paths below must not free the domain under us.
		where->second->releasing = true;
		debugDestroyLive(domain_);
		where = _domains.find(domain_);
	}

	if (_spare == domain_) {
		_spare = volatileDomain;
	}

	if (where != _domains.end()) {
		// Pending moves would touch the freed regions; regions return their chunks, then the handle table goes.
		for (const auto& [actorClass, region] : where->second->regions) {
			_relocation.discard(region.get());
		}
		where->second->regions.clear();
		where->second->handles.releaseAll();
		_domains.erase(where);
		Epoch::bump();
	}
	engine::acs::releaseDomain(domain_);
}

bool Registry::hasDomain(const DomainId domain_) const noexcept {
	return _domains.contains(domain_);
}

ptr<const ClusterRegion> Registry::region(const DomainId domain_, const ptr<const ActorClass> class_) const noexcept {
	const auto domain = _domains.find(domain_);
	if (domain == _domains.end()) {
		return nullptr;
	}

	const auto region = domain->second->regions.find(class_);
	return region != domain->second->regions.end() ? region->second.get() : nullptr;
}

Vector<ptr<Actor>> Registry::createActors(const ptr<const ActorClass> class_, const size_t count_, const DomainId domain_) {
	auto& region = regionFor(domain_, class_);
	const auto stride = class_->desc().stride;

	Vector<Handle> handles(count_);
	const auto slots = region.allocate(count_, handles);

	Vector<ptr<Actor>> result {};
	result.reserve(slots.size());
	for (size_t first = 0uLL; first < slots.size();) {
		auto last = first + 1uLL;
		while (last < slots.size() && slots[last] == slots[last - 1uLL] + stride) {
			++last;
		}

		class_->ops().construct(slots[first], static_cast<u32>(last - first), stride, engine::acs::ArchetypeInit { *this });
		for (; first < last; ++first) {
			result.emplace_back(actorAt(slots[first], *class_));
			result.back()->_handle = handles[first];
			indexGuid(*result.back());
			attachNumbers(*result.back());
		}
	}
	return result;
}

ptr<Actor> Registry::moveActor(const ptr<Actor> actor_, const DomainId domain_) {
	// Moving a mounted actor into volatileDomain would be detach (ruling 55).
	::hg::assertd(domain_ != volatileDomain);
	// A joined actor keeps its domain; readers of its universe hold on to where it lives.
	::hg::assertd(not actor_->getUniverse().has_value() || actor_->_handle.domain() == domain_);

	if (actor_->getArchetype() == nullptr) {
		// Pooled: the actor stays, its key moves; the uid is kept (ruling 54).
		const auto old = actor_->_handle;
		if (old.domain() == domain_) {
			return actor_;
		}

		const auto fresh = domainFor(domain_).handles.acquire(actor_, old.uid());
		if (fresh == Handle {}) {
			return actor_;
		}

		if (const auto where = _domains.find(old.domain()); where != _domains.end()) {
			where->second->handles.release(old);
		}
		actor_->_handle = fresh;
		attachNumbers(*actor_);
		// Homing out of volatileDomain makes no move entry (ruling 54); it enters the guid table instead.
		if (old.domain() != volatileDomain) {
			_moved.insert_or_assign(old.uid(), fresh.location());
			rehomeGuid(*actor_);

		} else {
			indexGuid(*actor_);
		}
		Epoch::bump();

		freeIfEmpty(old.domain());
		return actor_;
	}

	const auto from = locate(*actor_);
	::hg::assertrt(from.region != nullptr);
	const auto fromDomain = from.domain->handles.domain();
	if (fromDomain == domain_) {
		return actor_;
	}

	const auto* const actorClass = actor_->getArchetype();
	auto& target = regionFor(domain_, actorClass);
	Handle handle {};
	auto* const slot = target.allocate(from.handle.uid(), handle);
	if (slot == nullptr) {
		// Target domain is full (already reported); the actor stays where it is.
		return actor_;
	}

	actorClass->ops().relocate(from.slot, slot, 1u, actorClass->desc().stride);
	// Retired, not freed: a pointer to the old address taken this frame must not alias a new occupant.
	from.region->retire(from.slot);
	// The old handle is gone now; cached refs must not serve the moved-from slot until housekeep.
	Epoch::bump();

	auto* const moved = actorAt(slot, *actorClass);
	moved->_handle = handle;
	NumberStore::rebind(moved->getComponents(), slot - from.slot);
	attachNumbers(*moved);
	if (fromDomain != volatileDomain) {
		_moved.insert_or_assign(handle.uid(), handle.location());
		rehomeGuid(*moved);

	} else {
		indexGuid(*moved);
	}

	// Last step: may free the domain the actor left.
	freeIfEmpty(fromDomain);
	return moved;
}

void Registry::destroyArchetypeActor(const ptr<Actor> actor_) {
	const auto at = locate(*actor_);
	::hg::assertrt(at.region != nullptr);

	detachNumbers(*actor_);
	unindexGuid(*actor_);
	const auto* const actorClass = actor_->getArchetype();
	actorClass->ops().destroy(at.slot, 1u, actorClass->desc().stride);
	at.region->retire(at.slot);
	_moved.erase(at.handle.uid());
	Epoch::bump();

	// Last step: may free the domain and `at`'s region with it.
	freeIfEmpty(at.domain->handles.domain());
}

Handle Registry::handleOf(cref<Actor> actor_) const {
	return actor_._handle;
}

ptr<Actor> Registry::resolve(const Handle handle_) const noexcept {
	const auto domain = _domains.find(handle_.domain());
	if (domain == _domains.end()) {
		return relocated(handle_);
	}

	auto* const actor = domain->second->handles.resolve(handle_);
	return actor != nullptr ? actor : relocated(handle_);
}

ptr<Actor> Registry::resolve(const Handle handle_, const type_id expected_) const noexcept {
	const auto actor = resolve(handle_);
	return actor != nullptr && actor->getMetaClass()->is(expected_) ? actor : nullptr;
}

ptr<LogicComponent> Registry::resolveComponent(const ref<const ComponentKey> key_, const type_id expected_) const noexcept {
	auto* const actor = resolve(Handle::make(key_.actor, key_.owner));
	if (actor == nullptr || key_.serial == invalidSerial) {
		return nullptr;
	}

	ptr<LogicComponent> found = nullptr;
	if (const auto* const actorClass = actor->getArchetype(); actorClass != nullptr) {
		// The offset table is the cache: a sealed serial is the entry index.
		const auto offsets = actorClass->componentOffsets();
		const auto index = static_cast<size_t>(key_.serial);
		if (index >= offsets.size()) {
			return nullptr;
		}

		auto* const slot = reinterpret_cast<ptr<std::byte>>(actor) - actorClass->desc().actorOffset;
		found = std::launder(reinterpret_cast<ptr<HierarchyComponent>>(slot + offsets[index]));
	} else {
		const auto range = actor->getComponents();
		const auto where = FindIf(
			range.begin(),
			range.end(),
			[&key_](const auto* const entry_) { return entry_->serial() == key_.serial; }
		);
		if (where != range.end()) {
			found = *where;
		}
	}

	if (found == nullptr || found->serial() != key_.serial || not found->getMetaClass()->is(expected_)) {
		return nullptr;
	}
	return found;
}

bool Registry::bindKey(const ptr<Actor> actor_, const DomainId domain_) noexcept {
	// A full table reports itself.
	const auto handle = domainFor(domain_).handles.acquire(actor_, nextUid());
	if (handle == Handle {}) {
		return false;
	}

	actor_->_handle = handle;
	indexGuid(*actor_);
	attachNumbers(*actor_);
	return true;
}

void Registry::indexGuid(ref<const Actor> actor_) {
	const auto handle = actor_._handle;
	if (handle.domain() == volatileDomain || actor_.guid() == invalid_actor_guid) {
		return;
	}

	const auto [at, inserted] = _guids.try_emplace(actor_.guid(), handle);
	if (not inserted && at->second.uid() != handle.uid()) {
		const auto& g = actor_.guid();
		IM_CORE_ERRORF(
			"Duplicate actor guid {:08x}-{:04x}-{:04x}-{:016x} in a homed actor (uid {} vs {}); keeping the first.",
			g.pre,
			g.c0,
			g.c1,
			g.post,
			static_cast<u64>(at->second.uid()),
			static_cast<u64>(handle.uid())
		);
		::hg::assertd(false && "duplicate actor guid");
	}
}

void Registry::rehomeGuid(ref<const Actor> actor_) {
	const auto at = _guids.find(actor_.guid());
	if (at == _guids.end()) {
		indexGuid(actor_);

	} else if (at->second.uid() == actor_._handle.uid()) {
		at->second = actor_._handle;
	}
}

void Registry::unindexGuid(ref<const Actor> actor_) {
	const auto at = _guids.find(actor_.guid());
	if (at != _guids.end() && at->second.uid() == actor_._handle.uid()) {
		_guids.erase(at);
	}
}

ptr<Actor> Registry::relocated(const Handle handle_) const noexcept {
	const auto entry = _moved.find(handle_.uid());
	if (entry == _moved.end()) {
		return nullptr;
	}

	const auto domain = _domains.find(entry->second.domain());
	auto* const actor = domain != _domains.end() ?
		domain->second->handles.resolve(Handle::make(handle_.uid(), entry->second)) :
		nullptr;
	::hg::assertd(actor != nullptr && "stale move-map entry");
	return actor;
}

#include "Actor.hpp"

#include <Engine.Common/__macro.hpp>

#include "ActorInitializer.hpp"
#include "ActorRef.hpp"
#include "Class/ActorClass.hpp"
#include "../ActorModule.hpp"
#include "../Registry.hpp"
#include "../Change/NumberStore.hpp"
#include "../Component/HierarchyComponent.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Logging;
import Engine.Reflect;
import Engine.Scene;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;

/**/

using namespace hg;

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept;

	[[nodiscard]] Opt<Vector<ActorRef<>>> spawnInto(
		const ptr<const ActorClass> class_,
		const size_t count_,
		const FnRef<void(ref<Actor>, size_t)> init_,
		cref<Universe> universe_,
		Opt<ref<engine::core::Level>> level_
	);

	/**
	 * A missing key yields a null record slot that later dereferences, so every key hydrate reads is probed first.
	 */
	[[nodiscard]] bool acceptsRecord(
		const ptr<const ActorClass> class_,
		ref<const engine::serialization::StructScopedSlot> record_
	);
}

Actor::Actor(cref<ActorInitializer> initializer_) noexcept :
	_guid(initializer_._guid),
	_label(),
	_universe(None),
	_rootComponent(None),
	_archetype(initializer_._archetype),
	_components() {

	if (_archetype != nullptr) {
		// The root is entry 0, constructed in front of the actor before this constructor runs.
		auto* const slot = reinterpret_cast<std::byte*>(this) - _archetype->desc().actorOffset;
		const auto offsets = _archetype->componentOffsets();
		for (auto i = 0uLL; i < offsets.size(); ++i) {
			std::launder(reinterpret_cast<ptr<HierarchyComponent>>(slot + offsets[i]))->_serial = engine::acs::ComponentSerial { static_cast<u32>(i) };
		}
		_nextSerial = static_cast<u32>(offsets.size());
		_rootComponent = Some<ref<HierarchyComponent>>(
			*std::launder(reinterpret_cast<ptr<HierarchyComponent>>(slot + _archetype->componentOffsets().front()))
		);
	}
}

Actor::~Actor() noexcept = default;

ActorGuid Actor::guid() const noexcept {
	return _guid;
}

ref<const ActorLabel> Actor::label() const noexcept {
	return _label;
}

void Actor::setLabel(mref<ActorLabel> label_) {
	_label = ::hg::move(label_);
}

void Actor::unsafe_set_guid(cref<ActorGuid> guid_) {
	_guid = guid_;
}

bool Actor::carriesUnknownData() const noexcept {
	return _unknownData;
}

void Actor::markUnknownData() noexcept {
	_unknownData = true;
}

Opt<ref<engine::core::Universe>> Actor::getUniverse() const noexcept {
	return _universe;
}

Opt<ref<engine::core::Level>> Actor::getLevel() const noexcept {
	return _level;
}

Opt<ref<HierarchyComponent>> Actor::getRootComponent() const noexcept {
	return _rootComponent;
}

void Actor::setOwnerLevel(mref<Opt<ref<engine::core::Level>>> owner_) {
	_level = ::hg::move(owner_);
}

ptr<const ActorClass> Actor::getArchetype() const noexcept {
	return _archetype;
}

void Actor::rejectSealed(const std::string_view message_) const {
	// shortcut: sealed archetypes reject runtime component changes until de-optimization exists (spec 11).
	if (_archetype != nullptr) [[unlikely]] {
		::hg::panic(message_);
	}
}

void Actor::scheduleComponentRegister(const ptr<HierarchyComponent> component_) {
	_universe->getScene()->registerContext()->add(component_);
}

void Actor::scheduleComponentRemoval(mref<ptr<HierarchyComponent>> component_) {
	_universe->getScene()->registerContext()->remove(component_);
}

void Actor::scheduleComponentRelease(mref<ptr<LogicComponent>> component_) const {
	engine::ActorModule::get()->getRegistry()->releaseActorComponent(VolatileComponent<> { ::hg::move(component_) });
}

void Actor::placeNumbers(ref<HierarchyComponent> component_) {
	if (_numbers != nullptr) {
		_numbers->append(component_, getComponents());
	}
}

void Actor::destroyBranch(ref<HierarchyComponent> component_) {
	// A callback for one component of a branch may destroy another one, which left the set with the branch.
	if (not _components.contains(&component_)) {
		return;
	}

	const std::array alone { &component_ };
	const auto below = branchOf(component_);
	const auto branch = below.empty()
		? std::span<const ptr<HierarchyComponent>> { alone }
		: std::span<const ptr<HierarchyComponent>> { below };
	for (auto* const entry : branch) {
		_components.erase(entry);
	}
	if (_rootComponent.address() == &component_) {
		_rootComponent = None;
	}

	// The components are released below; cached component refs must not serve them.
	engine::acs::Epoch::bump();

	if (_numbers != nullptr) {
		_numbers->release(branch, getComponents());
	}
	for (auto* const entry : branch | std::views::reverse) {
		if (_universe.has_value()) {
			scheduleComponentRemoval(clone(entry));
		}
		scheduleComponentRelease(entry);
	}
}

Vector<ptr<HierarchyComponent>> Actor::branchOf(ref<HierarchyComponent> component_) const {
	const auto parentOf = [](const ptr<const HierarchyComponent> entry_) { return entry_->getParentComponent(); };
	if (not std::ranges::contains(_components.values(), &component_, parentOf)) {
		return {};
	}

	const auto serialOf = [](const ptr<const HierarchyComponent> entry_) { return entry_->_serial; };
	Vector<ptr<HierarchyComponent>> branch {};
	branch.reserve(_components.size());
	branch.push_back(&component_);
	for (auto* const entry : _components.values()) {
		if (entry->_serial > component_._serial) {
			branch.push_back(entry);
		}
	}
	if (not std::ranges::is_sorted(branch, {}, serialOf)) {
		std::ranges::sort(branch, {}, serialOf);
	}

	// A parent is always added before its children, so one pass in serial order finds the whole branch.
	auto count = 1uLL;
	for (auto* const entry : std::span { branch }.subspan(1uLL)) {
		const auto* const parent = entry->getParentComponent();
		if (parent == nullptr) {
			continue;
		}

		// The parent may belong to another actor and have the serial of a component of this one.
		const auto found = std::span { branch }.first(count);
		const auto at = hg::LowerBound(found, parent->_serial, {}, serialOf);
		if (at != found.end() && *at == parent) {
			branch[count++] = entry;
		}
	}
	branch.resize(count);
	return branch;
}

bool Actor::addComponent(mref<VolatileComponent<HierarchyComponent>> component_, Opt<ref<const AddComponentOptions>> options_) {

	rejectSealed("Actor::addComponent: sealed archetype actor rejects runtime components");

	if (_nextSerial == static_cast<u32>(engine::acs::invalidSerial)) {
		IM_CORE_ERROR("component serials of actor exhausted");
		::hg::assertd(false);
		scheduleComponentRelease(::hg::move(component_).release());
		return false;
	}

	component_->_serial = engine::acs::ComponentSerial { _nextSerial++ };

	if (not options_.is_null() && options_->autoRegister && not _universe.is_null()) {
		scheduleComponentRegister(component_.get());
	}

	if (options_.is_null() || options_->parent.is_null()) {
		::hg::assertrt(component_->getParentComponent() == nullptr && _rootComponent.is_null());
		auto* const component = ::hg::move(component_).release();
		_rootComponent = Some<ref<HierarchyComponent>>(*component);
		_components.insert(component);
		placeNumbers(*component);
		return true;
	}

	::hg::assertrt(component_->getParentComponent() == options_->parent.address());
	::hg::assertd(
		/* Check: Failed to ensure acknowledged parent component.*/
		_components.contains(component_->getParentComponent())
	);

	auto* const component = ::hg::move(component_).release();
	_components.insert(component);
	placeNumbers(*component);
	return true;
}

ComponentRange Actor::getComponents() const noexcept {
	if (_archetype == nullptr) {
		return ComponentRange::dynamic(_components);
	}

	const auto desc = _archetype->desc();
	return ComponentRange::archetype(
		const_cast<std::byte*>(reinterpret_cast<const std::byte*>(this)) - desc.actorOffset,
		_archetype->componentOffsets(),
		_archetype->startBitmap(),
		desc.actorOffset,
		_archetype->minAlign()
	);
}

void Actor::registerComponents(ref<engine::core::Universe> universe_, ref<IComponentRegisterContext> context_) {

	if (_universe != None && _universe.address() != std::addressof(universe_)) [[unlikely]] {
		IM_CORE_WARN("Tried to register actor components in a mismatching scene.");
		return;
	}

	_universe = Some<ref<engine::core::Universe>>(universe_);

	/**
	 * Guard for non rooted actor
	 */
	if (not _rootComponent.has_value()) {
		return;
	}

	/**
	 * Archetype entries are already ordered parent before child
	 */
	if (_archetype != nullptr) {
		for (auto* const entry : getComponents()) {
			context_.add(entry);
		}
		return;
	}

	/**
	 * Insert components ordered by hierarchy from parent to child (copy components)
	 */
	auto components { _components };

	auto iter { components.begin() };
	while (!components.empty()) {
		/**
		 *
		 */
		auto* const entry = *iter;
		const auto parent { entry->getParentComponent() };

		/**
		 *
		 */
		auto prevIter = components.find(parent);
		if (prevIter != components.end()) {
			iter = std::move(prevIter);
			continue;
		}

		/**
		 * Insert component
		 */
		context_.add(entry);

		/**
		 *
		 */
		auto nextIter { components.erase(iter) };
		iter = std::move(nextIter != components.end() ? nextIter : components.begin());
	}
}

void Actor::unregisterComponents(ref<IComponentRegisterContext> context_) {

	// TODO: Check whether we need to remove components in (hierarchical) order
	for (const auto& entry : getComponents()) {
		context_.remove(entry);
	}

	_universe = None;
}

template <>
void VolatileActor<Actor>::destroy(ptr<Actor> obj_) {

	::hg::assertd(obj_->getUniverse().is_null());
	auto registry = engine::ActorModule::get()->getRegistry();

	// Archetype components live in the actor's slot; they go with it, never to the per-type pools.
	if (obj_->getArchetype() != nullptr) {
		registry->destroyArchetypeActor(obj_);
		return;
	}

	for (auto* const component : obj_->getComponents()) {
		::hg::assertd(component->getTypeId().data);
		registry->releaseActorComponent(VolatileComponent<> { component });
	}
	registry->destroyActor(std::move(obj_));
}

bool hg::RegisterActorClass(ptr<const ActorClass> class_) noexcept {
	return actorRegistry().registerActorClass(class_);
}

Opt<ref<const ActorClass>> hg::FindActorClass(const type_id typeId_) noexcept {
	return actorRegistry().findActorClass(typeId_);
}

VolatileActor<> hg::CreateActor() {
	auto& registry = *engine::ActorModule::get()->getRegistry();
	return VolatileActor<> { registry.createActor(engine::acs::volatileDomain, ActorInitializer { registry }) };
}

Future<VolatileActor<>> hg::CreateActor(async_t) {
	auto& registry = *engine::ActorModule::get()->getRegistry();
	return Future<VolatileActor<>>::ready(VolatileActor<> { registry.createActor(engine::acs::volatileDomain, ActorInitializer { registry }) });
}

VolatileActor<> hg::CreateActor(ptr<const MetaClass> class_) noexcept {
	auto& registry = *engine::ActorModule::get()->getRegistry();
	return VolatileActor<> { registry.createActor(engine::acs::volatileDomain, class_, ActorInitializer { registry }) };
}

VolatileActor<> hg::CreateActor(ptr<const ActorClass> class_) noexcept {
	auto actors = actorRegistry().createActors(class_, 1uLL, engine::acs::volatileDomain);
	// Empty when the domain is full.
	return VolatileActor<> { actors.empty() ? ptr<Actor> { nullptr } : actors.front() };
}

Future<VolatileActor<>> hg::CreateActor(
	ptr<const ActorClass> class_,
	cref<SerializedActor> serialized_
) noexcept {
	// Validate before allocating, so a rejected record never holds a slot.
	if (not acceptsRecord(class_, serialized_.record)) {
		return Future<VolatileActor<>>::ready(VolatileActor<> { ptr<Actor> { nullptr } });
	}
	auto actor = CreateActor(class_);
	if (actor.get() == nullptr) {
		return Future<VolatileActor<>>::ready(::hg::move(actor));
	}
	engine::serialization::access::Structure<Actor>::hydrate(serialized_.record, *actor);
	return Future<VolatileActor<>>::ready(::hg::move(actor));
}

Future<Opt<ActorRef<>>> hg::CloneActorInto(cref<Actor> actor_, cref<Universe> universe_) noexcept {
	::hg::todo_panic();
}

Future<Opt<ActorRef<>>> hg::SpawnActor(ptr<const ActorClass> class_, cref<Universe> universe_) noexcept {
	auto refs = spawnInto(class_, 1uLL, [](ref<Actor>, size_t) {}, universe_, None);
	if (refs == None || refs.value().empty()) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	return Future<Opt<ActorRef<>>>::ready(Some(refs.value().front()));
}

Future<Opt<ActorRef<>>> hg::SpawnActor(
	ptr<const ActorClass> class_,
	cref<SerializedActor> serialized_,
	cref<Universe> universe_
) noexcept {
	auto created = ::hg::await(CreateActor(class_, serialized_)).value();
	if (created == nullptr) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	const auto level = universe_.unwrap()->getRootLevel();
	if (level == nullptr) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	return Future<Opt<ActorRef<>>>::ready(ActorRef<>::of(level->addActor(::hg::move(created))));
}

Future<Vector<ActorRef<>>> hg::SpawnActors(
	ptr<const ActorClass> class_,
	size_t count_,
	FnRef<void(ref<Actor>, size_t)> init_,
	cref<Universe> universe_,
	Opt<ref<engine::core::Level>> level_
) {
	auto refs = spawnInto(class_, count_, init_, universe_, level_);
	if (refs == None) {
		return Future<Vector<ActorRef<>>>::ready(Vector<ActorRef<>> {});
	}

	return Future<Vector<ActorRef<>>>::ready(::hg::move(refs).value());
}

bool hg::Destroy(mref<VolatileActor<>> actor_) noexcept {
	std::move(actor_).reset();
	return true;
}

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept {
		return *engine::ActorModule::get()->getRegistry();
	}

	[[nodiscard]] Opt<Vector<ActorRef<>>> spawnInto(
		const ptr<const ActorClass> class_,
		const size_t count_,
		const FnRef<void(ref<Actor>, size_t)> init_,
		cref<Universe> universe_,
		Opt<ref<engine::core::Level>> level_
	) {
		const auto root = universe_.unwrap()->getRootLevel();
		if (root == nullptr and not level_.has_value()) {
			return None;
		}
		auto* const level = level_.has_value() ? std::addressof(level_.value()) : root.get();

		if (level->domain() == engine::acs::volatileDomain) {
			IM_CORE_ERROR("Cannot spawn actors: no handle domain is left for the level.");
			return None;
		}

		auto actors = actorRegistry().createActors(class_, count_, level->domain());
		for (size_t index = 0uLL; index < actors.size(); ++index) {
			init_(*actors[index], index);
		}
		// Already in the level's domain, so addActor mounts without relocating.
		Vector<ActorRef<>> refs {};
		refs.reserve(actors.size());
		for (auto& actor : actors) {
			auto mounted = ActorRef<>::of(level->addActor(VolatileActor<> { ::hg::move(actor) }));
			// Invariant: SpawnActors only instantiates archetype classes, so every mounted actor has a handle.
			::hg::assertrt([&mounted] { return mounted.has_value(); });
			refs.emplace_back(mounted.value());
		}
		return Some(::hg::move(refs));
	}

	/**
	 * A missing key yields a null record slot that later dereferences, so every key hydrate reads is probed first.
	 */
	[[nodiscard]] bool acceptsRecord(
		const ptr<const ActorClass> class_,
		ref<const engine::serialization::StructScopedSlot> record_
	) {
		using engine::serialization::Symbols;
		using Kind = engine::serialization::ReadError::Kind;
		// Every reject reports on the slot, so a caller never sees a silent nullptr.
		const auto reject = [&record_](const Kind kind_, ptr<const char> detail_) {
			record_.slot()->fail(kind_, record_.slot()->getState().offset, 0LL, detail_);
			return false;
		};
		if (not record_.hasRecordSlot(Symbols::Type)
			|| not record_.hasRecordSlot(Symbols::Guid)
			|| not record_.hasRecordSlot(std::string_view { "label" })
			|| not record_.hasRecordSlot(Symbols::Components)) {
			return reject(Kind::eMissingField, "actor record misses '@type', '@guid', 'label' or 'components'");
		}

		if (engine::serialization::get_typeId_slot(record_) != class_->metaClass()->typeId()) {
			return reject(Kind::eTypeMismatch, "actor record type does not match the actor class");
		}

		return true;
	}
}

void Actor::debugSetNextSerial(const u32 next_) noexcept {
	_nextSerial = next_;
}

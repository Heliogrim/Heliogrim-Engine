#include "PendingRefs.hpp"

#include <Engine.ACS/ActorModule.hpp>
#include <Engine.ACS/Registry.hpp>

#include "../Actor/Actor.hpp"
#include "../Actor/Class/ActorClass.hpp"
#include "../Component/HierarchyComponent.hpp"

import Engine.Common;
import Engine.Reflect;
import Engine.Serialization;
import std;

using namespace hg;
using namespace hg::engine::acs;

namespace {
	/* A guid the table does not know becomes invalid, so it never reaches a live original. */
	[[nodiscard]] RefTarget freshTarget(ref<const FreshGuids> fresh_, ref<const RefTarget> stored_);

	[[nodiscard]] ptr<HierarchyComponent> findComponent(ref<Actor> actor_, ref<const ComponentLocator> locator_);

	[[nodiscard]] String locatorText(ref<const ComponentLocator> locator_);

	[[nodiscard]] String holderText(ref<Actor> owner_, ref<const PendingRef> entry_);
}

/**/

void PendingRefs::setOwner(const u32 staged_) noexcept {
	_owner = staged_;
}

void PendingRefs::push(u32 holder_, u32 ordinal_, mref<RefTarget> target_, bind_fn bind_, StringView field_, type_id expected_) {
	_entries.push_back(PendingRef { _owner, holder_, ordinal_, ::hg::move(target_), bind_, field_, expected_ });
}

void PendingRefs::truncate(const size_t size_) noexcept {
	if (size_ < _entries.size()) {
		_entries.erase(_entries.begin() + static_cast<std::ptrdiff_t>(size_), _entries.end());
	}
}

void PendingRefs::rebindHolder(const size_t from_, const ComponentSerial serial_) noexcept {
	for (size_t index = from_; index < _entries.size(); ++index) {
		if (_entries[index].holder == unboundHolder) {
			_entries[index].holder = static_cast<u32>(serial_);
		}
	}
}

u32 PendingRefs::owner() const noexcept {
	return _owner;
}

size_t PendingRefs::size() const noexcept {
	return _entries.size();
}

std::span<const PendingRef> PendingRefs::entries() const noexcept {
	return _entries;
}

Vector<UnresolvedRef> engine::acs::resolvePending(
	std::span<const ptr<Actor>> homed_,
	std::span<const PendingRef> entries_,
	const nmpt<const FreshGuids> fresh_
) {
	Vector<UnresolvedRef> unresolved {};
	if (entries_.empty()) {
		return unresolved;
	}

	ref<const Registry> registry = *engine::ActorModule::get()->getRegistry();
	for (const auto& entry : entries_) {
		auto* const owner = homed_[entry.owner];
		if (owner == nullptr) {
			continue;
		}

		auto fresh = RefTarget {};
		if (fresh_ != nullptr) {
			fresh = freshTarget(*fresh_, entry.target);
		}

		ref<const RefTarget> located = fresh_ != nullptr ? fresh : entry.target;
		const auto handle = registry.findHandle(located.actor);
		auto* const actor = handle.has_value() ? registry.resolve(handle.value()) : nullptr;
		if (actor == nullptr) {
			unresolved.push_back(UnresolvedRef { entry, UnresolvedReason::eNoActor, {} });
			continue;
		}

		ResolvedTarget target { handle.value(), {}, actor->getMetaClass()->typeId() };
		if (not std::holds_alternative<std::monostate>(entry.target.component)) {
			const auto* const component = findComponent(*actor, located.component);
			if (component == nullptr) {
				unresolved.push_back(UnresolvedRef { entry, UnresolvedReason::eNoComponent, {} });
				continue;
			}

			target.component = ComponentKey { target.actor.uid(), target.actor.location(), component->serial() };
			target.actual = component->getMetaClass()->typeId();
		}

		if (entry.bind(*owner, entry.holder, entry.ordinal, target) == BindResult::eMistyped) {
			unresolved.push_back(UnresolvedRef { entry, UnresolvedReason::eMistyped, target.actual });
		}
	}
	return unresolved;
}

void engine::acs::reportUnresolved(
	std::span<const ptr<Actor>> homed_,
	std::span<const UnresolvedRef> unresolved_,
	ref<serialization::LoadContext> ctx_
) {
	for (const auto& [entry, reason, actual] : unresolved_) {
		auto* const owner = homed_[entry.owner];

		String path = "actor " + encodeGuid4228(owner->guid());
		path += " / " + holderText(*owner, entry);
		path += " / ";
		path += entry.field.empty() ? "ref #" + std::to_string(entry.ordinal) : String { entry.field };

		const String target = encodeGuid4228(entry.target.actor);
		String note {};
		if (reason == UnresolvedReason::eNoActor) {
			note = "no live actor has guid " + target;

		} else if (reason == UnresolvedReason::eNoComponent) {
			note = "target actor " + target + " has no component " + locatorText(entry.target.component);

		} else if (reason == UnresolvedReason::eMistyped) {
			const auto subject = std::holds_alternative<std::monostate>(entry.target.component) ?
				"target actor " + target :
				"target component " + locatorText(entry.target.component) + " of actor " + target;
			note = std::format("{} has type {:#x}, expected {:#x}", subject, actual.data, entry.expected.data);

		} else {
			std::unreachable();
		}

		ctx_.warnAt(
			serialization::ReadError { serialization::ReadError::Kind::eUnresolvedReference, 0, 0, {} },
			::hg::move(path),
			Vector<String> { ::hg::move(note) }
		);
		owner->markUnknownData();
	}
}

/**/

namespace {
	RefTarget freshTarget(ref<const FreshGuids> fresh_, ref<const RefTarget> stored_) {
		const auto actor = fresh_.find(stored_.actor);
		auto target = RefTarget { actor.has_value() ? actor.value() : invalid_actor_guid, stored_.component };
		if (const auto* const guid = std::get_if<ComponentGuid>(&stored_.component)) {
			const auto component = fresh_.find(*guid);
			target.component = component.has_value() ? component.value() : invalid_component_guid;
		}
		return target;
	}

	ptr<HierarchyComponent> findComponent(ref<Actor> actor_, ref<const ComponentLocator> locator_) {
		const auto* const guid = std::get_if<ComponentGuid>(&locator_);
		Opt<u32> index = None;

		if (const auto* const key = std::get_if<String>(&locator_)) {
			if (const auto* const actorClass = actor_.getArchetype(); actorClass != nullptr) {
				index = actorClass->findEntry(*key);
			}

		} else if (const auto* const entry = std::get_if<LayoutEntry>(&locator_)) {
			const auto* const actorClass = actor_.getArchetype();
			if (actorClass != nullptr && actorClass->layoutHash() == entry->layoutHash
				&& entry->entry < actorClass->entries().size()) {
				index = SomeVal<u32>(entry->entry);
			}
		}

		if (guid != nullptr ? *guid == invalid_component_guid : not index.has_value()) {
			return nullptr;
		}

		auto&& components = actor_.getComponents();
		const auto found = ::hg::FindIf(
			components,
			[&](const auto* const component_) {
				return guid != nullptr ? component_->guid() == *guid : component_->serial() == ComponentSerial { index.value() };
			}
		);
		return found != components.end() ? *found : nullptr;
	}

	String locatorText(ref<const ComponentLocator> locator_) {
		if (const auto* const guid = std::get_if<ComponentGuid>(&locator_)) {
			return encodeGuid4228(*guid);
		}

		if (const auto* const key = std::get_if<String>(&locator_)) {
			return *key;
		}

		return "entry " + std::to_string(std::get<LayoutEntry>(locator_).entry);
	}

	String holderText(ref<Actor> owner_, ref<const PendingRef> entry_) {
		if (entry_.holder == actorHolder) {
			if (const auto* const actorClass = owner_.getArchetype(); actorClass != nullptr) {
				if (const auto key = actorClass->refEntryKey(entry_.ordinal); key.has_value()) {
					return key.value();
				}
			}
			return "actor";
		}

		auto&& components = owner_.getComponents();
		const auto found = ::hg::FindIf(
			components,
			[&](const auto* const component_) {
				return static_cast<u32>(component_->serial()) == entry_.holder;
			}
		);
		if (found != components.end()) {
			return encodeGuid4228((*found)->guid());
		}

		return "component #" + std::to_string(entry_.holder);
	}
}

#include "MessageTable.hpp"

#include <Engine.ACS/Actor/Actor.hpp>
#include <Engine.ACS/Actor/Class/ActorClass.hpp>
#include <Engine.ACS/Component/LogicComponent.hpp>

#include "../Registry.hpp"
#include "Apply.hpp"
#include "Target.hpp"

import std;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

Target hg::engine::acs::targetOf(ref<const Registry> registry_, ref<const Actor> actor_) noexcept {
	const auto handle = registry_.handleOf(actor_);
	return handle.domain() == volatileDomain ? Target {} : Target { handle };
}

Target hg::engine::acs::rekeyed(Target target_, ref<const MoveMap> moved_) noexcept {
	if (moved_.empty()) {
		return target_;
	}
	const auto it = moved_.find(target_.handle.uid());
	if (it == moved_.end() || it->second == target_.handle.location()) {
		return target_;
	}
	return Target { Handle::make(target_.handle.uid(), it->second) };
}

ResolvedComponent hg::engine::acs::resolveTarget(
	ref<const Registry> registry_,
	const Target subject_,
	ref<const MessageInfo> message_,
	const u16 component_
) noexcept {

	const auto actor = registry_.resolve(subject_.handle);
	if (actor == nullptr || subject_.handle.domain() == volatileDomain) {
		return { nullptr, false };
	}

	auto serial = invalidSerial;
	auto remaining = component_;
	if (const auto* const actorClass = actor->getArchetype(); actorClass != nullptr) {
		// Sealed actor: the entry index is the serial.
		const auto entries = actorClass->entries();
		const auto types = actorClass->entryTypes();
		for (auto index = 0uz; index < entries.size(); ++index) {
			if (types[entries[index].typeIndex].tag != message_.component) {
				continue;
			}

			if (remaining-- == 0u) {
				serial = static_cast<ComponentSerial>(index);
				break;
			}
		}

	} else {
		for (auto* const entry : actor->getComponents()) {
			if (entry->getMetaClass()->typeId() != message_.componentType) {
				continue;
			}

			if (remaining-- == 0u) {
				serial = entry->serial();
				break;
			}
		}
	}

	if (serial == invalidSerial) {
		return { nullptr, true };
	}

	const auto key = ComponentKey { subject_.handle.uid(), subject_.handle.location(), serial };
	auto* const component = registry_.resolveComponent(key, message_.componentType);
	if (component == nullptr) {
		return { nullptr, true };
	}

	::hg::assertd(message_.downcast != nullptr);
	return { message_.downcast != nullptr ? message_.downcast(component) : nullptr, true };
}

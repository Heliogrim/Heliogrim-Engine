#pragma once

#include "Actor.hpp"

#include <Engine.ACS/Serialization/SerializationModule.hpp>

#include "ActorInitializer.hpp"
#include "Class/ActorClass.hpp"
#include "../Component/LogicComponent.hpp"
#include "../Serialization/FreshGuids.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg;

template <>
void access::Structure<Actor>::serialize(
	const Actor& self_,
	mref<StructScopedSlot> record_
) {

	insert_guid_slot(record_, self_._guid);
	insert_typeId_slot(record_, self_.getMetaClass<>()->typeId());
	if (const auto engine = Engine::getEngine(); engine != nullptr) {
		engine::SerializationModule::get()->migrations().writeRevision(record_, self_.getMetaClass<>()->typeId());
	}
	record_.insertSlot<String>("label"sv) << self_._label.text;

	/**/

	if (const auto archetype = self_.getArchetype(); archetype != nullptr) {
		archetype->ops().serialize(
			reinterpret_cast<ptr<const std::byte>>(std::addressof(self_)) - archetype->desc().actorOffset,
			record_
		);
		return;
	}

	// Dynamic actors only: generic component sequence.

	const auto serial = engine::SerializationModule::get();
	auto components = record_.insertRecordSlot(Symbols::Components).intoSeq();

	u64 idx = 0;
	const auto actorComponents = self_.getComponents();
	for (auto* const component : actorComponents) {

		s8 recordParentIdx = -1;
		if (component->getParentComponent() != nullptr) {
			const auto parentIt = std::ranges::find(actorComponents, component->getParentComponent());
			::hg::assertd(parentIt != actorComponents.end());
			recordParentIdx = static_cast<s8>(std::distance(actorComponents.begin(), parentIt));
		}

		/**/

		auto record = components.addRecordSlot().intoStruct();
		record.insertSlot<s8>(Symbols::Parent) << recordParentIdx;

		/**/

		const auto fnSet = serial->getComponentScheme(component->getTypeId());
		::hg::assertrt(fnSet.has_value());

		fnSet->serialize(*component, ::hg::move(record));
		++idx;
	}
}

template <>
void access::Structure<Actor>::hydrate(cref<StructScopedSlot> record_, ref<Actor> target_) {

	const auto checkTypeId = get_typeId_slot(record_);
	if (checkTypeId != target_.getMetaClass<>()->typeId()) {
		record_.slot()->fail(
			ReadError::Kind::eTypeMismatch,
			record_.slot()->getState().offset,
			0LL,
			"actor record type does not match the target actor"
		);
		return;
	}

	/**/

	// Loads run create -> hydrate in volatileDomain -> home (guid entry written at homing, ruling 54);
	// an in-place (streaming) hydrate into a homed actor must re-index its guid entry instead.
	// The guid table indexes homed actors; rewriting the guid is only valid before homing.
	::hg::assertd(target_._handle.domain() == engine::acs::volatileDomain);
	target_._guid = engine::acs::get_load_guid_slot<ActorGuid>(record_);
	record_.getSlot<String>("label"sv) >> target_._label.text;

	/**/

	if (const auto archetype = target_.getArchetype(); archetype != nullptr) {
		archetype->ops().hydrate(
			reinterpret_cast<ptr<std::byte>>(std::addressof(target_)) - archetype->desc().actorOffset,
			record_
		);
	}
}

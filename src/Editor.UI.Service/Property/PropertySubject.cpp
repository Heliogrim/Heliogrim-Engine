#include "PropertySubject.hpp"

import Engine.ACS;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::acs;
using namespace hg::engine;
using namespace hg;

bool service::sameSubject(ref<const ComponentKey> left_, ref<const ComponentKey> right_) noexcept {
	return left_.actor == right_.actor && left_.serial == right_.serial;
}

ComponentKey service::keyOf(nmpt<const Actor> actor_) {
	const auto actor = ActorRef<>::of(actor_.get());
	if (not actor.has_value()) {
		return {};
	}

	return { .actor = actor->handle().uid(), .owner = actor->handle().location(), .serial = invalidSerial };
}

ComponentKey service::keyOf(nmpt<const HierarchyComponent> component_) {
	const auto component = ComponentRef<HierarchyComponent>::of(component_.get());
	return component.has_value() ? component->key() : ComponentKey {};
}

ComponentKey service::actorKeyOf(ref<const ComponentKey> key_) {
	auto key = key_;
	key.serial = ComponentKey {}.serial;
	return key;
}

bool service::isActorKey(ref<const ComponentKey> key_) noexcept {
	return key_.serial == ComponentKey {}.serial;
}

ptr<Actor> service::resolveActor(ref<const ComponentKey> key_) {
	if (key_.serial != invalidSerial || key_ == ComponentKey {}) {
		return nullptr;
	}

	return ActorModule::get()->getRegistry()->resolve(Handle::make(key_.actor, key_.owner));
}

#include "PropertyTarget.hpp"

import Engine.Core;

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

PropertyTarget::PropertyTarget(reflow::Source<ComponentKey> key_) :
	_key(std::move(key_)) {}

ComponentKey PropertyTarget::key() const {
	auto key = ComponentKey {};
	::hg::discard = _key.read(key);
	return key;
}

ptr<Actor> PropertyTarget::resolveActor() const {
	const auto current = key();
	if (current.serial != invalidSerial) {
		return nullptr;
	}

	return ActorModule::get()->getRegistry()->resolve(Handle::make(current.actor, current.owner));
}

ptr<LogicComponent> PropertyTarget::resolveComponent(const type_id type_) const {
	return ActorModule::get()->getRegistry()->resolveComponent(key(), type_);
}

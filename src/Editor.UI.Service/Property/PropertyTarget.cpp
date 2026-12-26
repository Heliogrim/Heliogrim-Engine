#include "PropertyTarget.hpp"

import Engine.ACS;
import Engine.Reflow;
import std;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::acs;
using namespace hg::engine;
using namespace hg;

PropertyTarget::PropertyTarget(reflow::Source<ComponentKey> key_) :
	_key(std::move(key_)) {}

ComponentKey PropertyTarget::key() const {
	auto key = ComponentKey {};
	::hg::discard = _key.read(key);
	return key;
}

ptr<Actor> PropertyTarget::resolveActor() const {
	return service::resolveActor(key());
}

ptr<LogicComponent> PropertyTarget::resolveComponent(const type_id type_) const {
	return ActorModule::get()->getRegistry()->resolveComponent(key(), type_);
}

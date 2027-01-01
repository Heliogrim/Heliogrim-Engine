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
	_key(std::move(key_)),
	_resets(make_sptr<Vector<reset_fn>>()) {}

void PropertyTarget::addReset(reset_fn reset_) {
	_resets->emplace_back(std::move(reset_));
}

u32 PropertyTarget::resetAll() const {
	auto written = 0u;
	for (const auto& reset : *_resets) {
		if (reset(*this)) {
			++written;
		}
	}
	return written;
}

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

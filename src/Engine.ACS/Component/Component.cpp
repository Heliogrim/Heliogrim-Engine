module;

module Engine.ACS;

import Engine.Common;
import Engine.Core;

using namespace hg;

template <>
void VolatileComponent<LogicComponent>::destroy(ptr<LogicComponent> obj_) {
	auto registry = engine::ActorModule::get()->getRegistry();
	registry->releaseActorComponent(VolatileComponent<> { ::hg::move(obj_) });
}

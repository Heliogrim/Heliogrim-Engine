#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	/* Same actor and component; the location is left out, it changes when the actor moves to another domain. */
	[[nodiscard]] bool sameSubject(ref<const engine::acs::ComponentKey> left_, ref<const engine::acs::ComponentKey> right_) noexcept;

	/* invalidSerial = the actor itself; a default key = nothing. */
	[[nodiscard]] engine::acs::ComponentKey keyOf(nmpt<const Actor> actor_);

	[[nodiscard]] engine::acs::ComponentKey keyOf(nmpt<const HierarchyComponent> component_);

	/* The actor of an actor key; nullptr for a component key and once the actor is gone. */
	[[nodiscard]] ptr<Actor> resolveActor(ref<const engine::acs::ComponentKey> key_);
}

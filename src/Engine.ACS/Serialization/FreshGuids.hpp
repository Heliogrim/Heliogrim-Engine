#pragma once

#include "../Traits.hpp"
#include "../Actor/ActorGuid.hpp"
#include "../Component/ComponentGuid.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Serialization;
import Engine.Serialization.Structures;
#endif

namespace hg::engine::acs {
	/**
	 * Fresh guids for the actors and components of a load, by the guid they are stored with.
	 *
	 * Loads that share one table see each other's actors; a second copy of the same data needs its own table.
	 */
	class FreshGuids final {
	private:
		DenseMap<ActorGuid, ActorGuid> _actors;
		DenseMap<ComponentGuid, ComponentGuid> _components;

	public:
		/* An invalid guid stays invalid. */
		[[nodiscard]] ActorGuid assign(ref<const ActorGuid> stored_);

		[[nodiscard]] ComponentGuid assign(ref<const ComponentGuid> stored_);

		[[nodiscard]] Opt<ActorGuid> find(ref<const ActorGuid> stored_) const;

		[[nodiscard]] Opt<ComponentGuid> find(ref<const ComponentGuid> stored_) const;
	};

	/* The guid the object of `record_` gets: the stored one, or its fresh one if the load carries a table. */
	template <typename GuidType_>
	[[nodiscard]] GuidType_ get_load_guid_slot(ref<const serialization::StructScopedSlot> record_) {
		const auto stored = serialization::get_guid_slot<GuidType_>(record_);
		const auto& root = record_.slot()->getState().root;
		const auto ctx = root != nullptr ? root->context : nullptr;
		const auto fresh = ctx != nullptr ? ctx->freshGuids() : nullptr;
		return fresh != nullptr ? fresh->assign(stored) : stored;
	}
}

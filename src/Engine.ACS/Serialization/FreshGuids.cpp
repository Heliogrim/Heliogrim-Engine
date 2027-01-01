module;

module Engine.ACS;

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	template <typename Guid_>
	[[nodiscard]] Opt<Guid_> findGuid(ref<const DenseMap<Guid_, Guid_>> guids_, ref<const Guid_> stored_);
}

/**/

// Members of declarations that stay attached to the global module.
extern "C++" {
	ActorGuid FreshGuids::assign(ref<const ActorGuid> stored_) {
		if (stored_ == invalid_actor_guid) {
			return stored_;
		}

		const auto [entry, inserted] = _actors.try_emplace(stored_);
		if (inserted) {
			entry->second = generate_actor_guid();
		}
		return entry->second;
	}

	ComponentGuid FreshGuids::assign(ref<const ComponentGuid> stored_) {
		if (stored_ == invalid_component_guid) {
			return stored_;
		}

		const auto [entry, inserted] = _components.try_emplace(stored_);
		if (inserted) {
			entry->second = generate_component_guid();
		}
		return entry->second;
	}

	Opt<ActorGuid> FreshGuids::find(ref<const ActorGuid> stored_) const {
		return findGuid(_actors, stored_);
	}

	Opt<ComponentGuid> FreshGuids::find(ref<const ComponentGuid> stored_) const {
		return findGuid(_components, stored_);
	}
}

/**/

namespace {
	template <typename Guid_>
	Opt<Guid_> findGuid(ref<const DenseMap<Guid_, Guid_>> guids_, ref<const Guid_> stored_) {
		const auto found = guids_.find(stored_);
		return found != guids_.end() ? SomeVal<Guid_>(found->second) : Opt<Guid_> { None };
	}
}

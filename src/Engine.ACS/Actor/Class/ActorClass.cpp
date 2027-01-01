module;

module Engine.ACS;

import Engine.Asserts;
import Engine.Common;

using namespace hg;

// Members of declarations that stay attached to the global module.
extern "C++" {
	Opt<u32> ActorClass::findEntry(const StringView key_) const noexcept {
		const auto entry = _ops.findEntry(key_);
		if (entry == ~0u) {
			return None;
		}

		return SomeVal<u32>(entry);
	}

	Opt<String> ActorClass::refEntryKey(const u32 ordinal_) const {
		if (_ops.refEntryKey == nullptr) {
			return None;
		}

		auto key = _ops.refEntryKey(ordinal_);
		if (key.empty()) {
			return None;
		}

		return SomeVal<String>(::hg::move(key));
	}

	void ActorClass::rebind(ref<HierarchyComponent> component_, const ptr<Actor> owner_, const ptr<HierarchyComponent> parent_) noexcept {
		component_._owner.cached = owner_;
		component_._parent = parent_;
	}

	void ActorClass::rebindRoot(ref<Actor> actor_, ref<HierarchyComponent> root_) noexcept {
		actor_._rootComponent = Some<ref<HierarchyComponent>>(root_);
	}

	void ActorClass::restoreGuid(ref<Actor> actor_, ref<const ActorGuid> guid_) noexcept {
		::hg::assertd(actor_._handle == engine::acs::Handle {});
		actor_.unsafe_set_guid(guid_);
		for (auto* const component : actor_.getComponents()) {
			component->_owner.guid = guid_;
		}
	}

	void ActorClass::reseat(ref<Actor> dst_, ref<Actor> src_) noexcept {
		// The destination members hold byte copies that share the source's storage; treat them as raw memory.
		std::construct_at(std::addressof(dst_._label), ::hg::move(src_._label));
		std::construct_at(std::addressof(dst_._components), ::hg::move(src_._components));
		std::destroy_at(std::addressof(src_._label));
		std::destroy_at(std::addressof(src_._components));
	}
}

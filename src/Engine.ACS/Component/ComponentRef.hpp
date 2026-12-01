#pragma once

#include <Engine.ACS/Actor/ActorRef.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg {
	/**
	 * Stable reference to a component of a keyed actor: the owning actor's key plus the component's serial.
	 *
	 * A default constructed ref is empty and never resolves; valid refs only come from `of` or the engine.
	 */
	template <typename Type_>
	struct ComponentRef {
	private:
		friend struct ::hg::engine::acs::RefAccess;

	public:
		constexpr ComponentRef() noexcept = default;

	private:
		engine::acs::ComponentKey _key {};
		mutable ptr<Type_> _cached = nullptr;
		mutable u64 _epoch = ~0uLL;

	public:
		/**
		 * @returns a ref to a component of a keyed actor, None for nullptr, an unowned component or an owner in the volatile domain
		 */
		[[nodiscard]] static Opt<ComponentRef> of(const ptr<const Type_> component_) {
			if (component_ == nullptr) {
				return None;
			}
			const ptr<const Actor> owner = component_->getOwner();
			auto actor = ActorRef<Actor>::of(owner);
			if (not actor.has_value()) {
				return None;
			}
			ComponentRef result {};
			result._key = { actor.value()._handle.uid(), actor.value()._handle.location(), component_->serial() };
			return Some(result);
		}

		[[nodiscard]] ref<const engine::acs::ComponentKey> key() const noexcept {
			return _key;
		}

		[[nodiscard]] Opt<ref<Type_>> get() const noexcept {
			if (_epoch != engine::acs::Epoch::current()) {
				// The key may come from a loaded layout; the registry rejects one that names no live component of the right type.
				const auto core = engine::Engine::getEngine();
				_cached = core && _key.owner.domain() != engine::acs::volatileDomain ?
					static_cast<ptr<Type_>>(engine::ActorModule::get()->getRegistry()->resolveComponent(
						_key,
						typename ::hg::refl::query_type_id<Type_>::result {}()
					)) :
					nullptr;
				_epoch = engine::acs::Epoch::current();
			}
			if (_cached == nullptr) {
				return None;
			}
			return Some(*_cached);
		}
	};
}

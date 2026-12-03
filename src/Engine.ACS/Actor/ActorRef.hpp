#pragma once

#include <Engine.ACS/ActorModule.hpp>
#include <Engine.ACS/Registry.hpp>
#include <Engine.ACS/Handle/Epoch.hpp>
#include <Engine.ACS/Handle/Handle.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Core;
#endif

namespace hg::engine::acs {
	struct RefAccess;
}

namespace hg {
	class Actor;
	class Level;
	class Universe;

	template <typename>
	struct ComponentRef;

	/**
	 * Stable reference to an archetype actor; re-resolves its handle once per relocation epoch.
	 *
	 * A default constructed ref is empty and never resolves; valid refs only come from `of` or the engine.
	 */
	template <typename Type_ = Actor>
	struct ActorRef {
		template <typename>
		friend struct ActorRef;
		template <typename>
		friend struct ComponentRef;
		friend struct ::hg::engine::acs::RefAccess;
		friend class ::hg::Level;
		friend class ::hg::Universe;

	public:
		constexpr ActorRef() noexcept = default;

	private:
		constexpr explicit ActorRef(const engine::acs::Handle handle_) noexcept :
			_handle(handle_) {}

	private:
		// get() writes the cache and the location: a ref is single-thread like the registry, never read it from two fibers at once.
		mutable engine::acs::Handle _handle {};
		mutable ptr<Type_> _cached = nullptr;
		mutable u64 _epoch = ~0uLL;

	public:
		/**
		 * @returns a ref to a keyed actor in a level's domain, None for nullptr or an actor still in the volatile domain
		 */
		[[nodiscard]] static Opt<ActorRef> of(const ptr<const Type_> actor_) {
			if (actor_ == nullptr) {
				return None;
			}
			const auto core = engine::Engine::getEngine();
			if (core == nullptr) {
				return None;
			}
			const auto handle = engine::ActorModule::get()->getRegistry()->handleOf(*actor_);
			if (handle == engine::acs::Handle {} || handle.domain() == engine::acs::volatileDomain) {
				return None;
			}
			return Some(ActorRef { handle });
		}

		/** The location is healed on the next get(), so it can be stale and copies can differ; identity is uid(), compare uids, not handles. */
		[[nodiscard]] engine::acs::Handle handle() const noexcept {
			return _handle;
		}

		[[nodiscard]] Opt<ref<Type_>> get() const noexcept {
			// The volatile domain is no home for a ref.
			if (_handle.domain() == engine::acs::volatileDomain) {
				return None;
			}
			if (_epoch != engine::acs::Epoch::current()) {
				const auto core = engine::Engine::getEngine();
				// The handle may come from a loaded file; a wrong class resolves to none.
				_cached = core ?
					static_cast<ptr<Type_>>(engine::ActorModule::get()->getRegistry()->resolve(_handle, typename ::hg::refl::query_type_id<Type_>::result {}())) :
					nullptr;
				if (_cached != nullptr) {
					// Same uid; only the location may have changed [51].
					_handle = engine::ActorModule::get()->getRegistry()->handleOf(*_cached);
				}
				_epoch = engine::acs::Epoch::current();
			}
			if (_cached == nullptr) {
				return None;
			}
			return Some(*_cached);
		}
	};
}

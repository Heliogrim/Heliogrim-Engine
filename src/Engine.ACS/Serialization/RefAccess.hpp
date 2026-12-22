#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg {
	template <typename>
	struct ActorRef;

	template <typename>
	struct ComponentRef;
}

namespace hg::engine::acs {
	template <typename>
	inline constexpr bool is_actor_ref_v = false;

	template <typename Type_>
	inline constexpr bool is_actor_ref_v<ActorRef<Type_>> = true;

	template <typename>
	inline constexpr bool is_component_ref_v = false;

	template <typename Type_>
	inline constexpr bool is_component_ref_v<ComponentRef<Type_>> = true;

	// Ref members are private; layout dump/load and `bind_ref` are their only raw accessors besides the refs themselves.
	struct RefAccess {
		template <typename Ref_>
		[[nodiscard]] static auto& handle(ref<Ref_> ref_) noexcept {
			return ref_._handle;
		}

		template <typename Ref_>
		[[nodiscard]] static auto& key(ref<Ref_> ref_) noexcept {
			return ref_._key;
		}

		template <typename Ref_>
		[[nodiscard]] static auto& cached(ref<Ref_> ref_) noexcept {
			return ref_._cached;
		}

		template <typename Ref_>
		[[nodiscard]] static auto& epoch(ref<Ref_> ref_) noexcept {
			return ref_._epoch;
		}
	};

	// ActorRef / ComponentRef: a handle plus a per-session pointer cache.
	template <typename Type_>
	concept ref_field = is_actor_ref_v<std::remove_cv_t<Type_>> || is_component_ref_v<std::remove_cv_t<Type_>>;

	template <typename Type_>
	[[nodiscard]] consteval auto refs_of() noexcept {
		if constexpr (requires { engine::serialization::access::Layout<Type_>::refs; }) {
			return engine::serialization::access::Layout<Type_>::refs;

		} else {
			return std::tuple {};
		}
	}
}

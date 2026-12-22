#pragma once

#include <Engine.ACS/Archetype/LayoutInfo.hpp>
#include <Engine.Serialization/Access/__fwd.hpp>

#include "../Archetype/InheritArchetype.hpp"
#include "RefAccess.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
import Engine.Common;
#endif

namespace hg::engine::acs {
	// An incomplete `StructureRefs` fails the requirement, so types without refs need no specialization.
	template <typename Type_>
	[[nodiscard]] consteval auto structure_refs_of() noexcept {
		if constexpr (requires { engine::serialization::access::StructureRefs<Type_>::refs; }) {
			return engine::serialization::access::StructureRefs<Type_>::refs;

		} else {
			return std::tuple {};
		}
	}

	template <typename Type_>
	inline constexpr bool needs_resolve_v =
		std::tuple_size_v<decltype(refs_of<Type_>())> != 0uLL ||
		std::tuple_size_v<decltype(structure_refs_of<Type_>())> != 0uLL;

	template <typename Archetype_>
	inline constexpr bool archetype_needs_resolve_v = [] {
		using info = LayoutInfo<typename Archetype_::layout, Archetype_>;
		return []<u32... Slots_>(std::integer_sequence<u32, Slots_...>) {
			return (needs_resolve_v<slot_type_t<info, Slots_>> || ...);
		}(std::make_integer_sequence<u32, info::slot_count> {});
	}();
}

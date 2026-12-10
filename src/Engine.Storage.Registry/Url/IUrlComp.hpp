#pragma once

#include <Engine.Common/__macro.hpp>

#include "Scheme.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::storage {
	/**/

	template <class Derived_>
	class IUrlComp;

	template <class Type_>
	concept IsUrlComp = std::derived_from<Type_, IUrlComp<Type_>> && requires(const Type_& obj_) {
		{ obj_.encode() } -> std::same_as<Opt<Utf8String>>;
		{ obj_.scheme() } -> std::same_as<UrlScheme>;
	};

	/**/

	template <class Derived_>
	class macro_novtable IUrlComp {
	protected:
		// Attention: We may need to defer the constructor instantiation...
		constexpr IUrlComp() noexcept {
			static_assert(IsUrlComp<Derived_>);
		}

	public:
		constexpr IUrlComp(const IUrlComp&) noexcept = default;

		constexpr IUrlComp(IUrlComp&&) noexcept = default;

		constexpr ~IUrlComp() noexcept = default;

	public:
		constexpr ref<IUrlComp> operator=(cref<IUrlComp>) noexcept = default;

		constexpr ref<IUrlComp> operator=(mref<IUrlComp>) noexcept = default;
	};
}

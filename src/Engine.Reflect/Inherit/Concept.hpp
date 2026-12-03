#pragma once

#include "../Meta/TypedMetaClass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class ClassMetaBase;
}

namespace hg {
	namespace {
		template <typename Type_>
		struct remove_restricted {
			using type = Type_;
		};

		template <typename Type_>
		struct remove_restricted<__restricted_ptr<Type_>> {
			using type = ptr<Type_>;
		};

		template <typename Type_>
		using remove_restricted_t = typename remove_restricted<Type_>::type;

		template <typename Left_, typename Right_>
		concept unconstrained_same = std::same_as<remove_restricted_t<Left_>, Right_>;

		template <class Type_>
		concept __DirectMetaInherit = requires(const Type_& obj_) {
			{ obj_.template getMetaClass<Type_>() } -> unconstrained_same<ptr<const TypedMetaClass<Type_>>>;
		};

		template <
			class Type_,
			class RetTy_ = decltype(std::declval<Type_>().getMetaClass())>
		concept __IndirectMetaInherit = std::derived_from<Type_, typename RetTy_::target_type>;
	}

	template <class Type_>
	concept ClassHasMeta =
		(std::same_as<ClassMetaBase, Type_> || __DirectMetaInherit<Type_> || __IndirectMetaInherit<Type_>) &&
		__HasInheritTypeList<Type_> &&
		std::derived_from<Type_, ClassMetaBase>;

	/** A type without its own InheritMeta reports its base's metaclass, so typed lookups miss it. */
	template <typename Type_>
	concept HasOwnMetaClass = std::same_as<typename Type_::template meta_class<>::target_type, Type_>;
}

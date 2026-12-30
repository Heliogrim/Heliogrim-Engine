#pragma once

#include "ChangeKinds.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg::engine::acs {
	struct ChangeWish {
	public:
		// This class and all derived from it.
		type_id kind;
		ChangeKinds values {};

	public:
		template <typename Type_>
		[[nodiscard]] static ChangeWish of(const ChangeKinds kinds_) noexcept {
			return ChangeWish { .kind = typename ::hg::refl::query_type_id<Type_>::result {}(), .values = kinds_ };
		}
	};
}

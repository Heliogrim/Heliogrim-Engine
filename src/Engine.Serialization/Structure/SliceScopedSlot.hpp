#pragma once

#include <Engine.Common/__macro.hpp>

#include "ScopedStructureSlot.hpp"
#include "ScopedSlotGuard.hpp"
#include "SliceSlot.hpp"
#include "SubstitutionSlot.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::serialization {
	template <typename ValueType_, template <typename...> typename SliceType_>
	class SliceScopedSlot final :
		TypeScopedSlot<SliceType_<ValueType_>> {
	public:
		using this_type = SliceScopedSlot<ValueType_, SliceType_>;
		using underlying_type = TypeScopedSlot<SliceType_<ValueType_>>;

		using value_type = typename underlying_type::value_type;

	public:
		SliceScopedSlot(mref<ScopedSlotState> scopedState_, mref<StructureSlotState> state_) :
			underlying_type(std::move(scopedState_), make_sptr<SliceSlot<ValueType_, SliceType_>>(std::move(state_))) {}

		~SliceScopedSlot() override = default;

	public:
		void operator<<(cref<value_type> value_) override {
			const auto guard = ScopedSlotGuard { this, ScopedSlotGuardMode::eWrite };
			(*underlying_type::slot()) << value_;
		}

		void operator>>(ref<value_type> value_) const override {
			const auto guard = ScopedSlotGuard { this, ScopedSlotGuardMode::eRead };
			(*underlying_type::slot()) >> value_;
		}
	};
}
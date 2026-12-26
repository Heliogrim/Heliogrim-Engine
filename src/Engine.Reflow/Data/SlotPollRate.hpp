#pragma once

#include <Engine.Reflow.Attributes/Data/Base/InputDataAttributes.hpp>

#include "PollRate.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	template <ref<const StringView> Name_>
	constexpr PollRate slotPollRate = PollRate::eHz4;

	template <>
	inline constexpr PollRate slotPollRate<attr::InputData::value> = PollRate::eHz30;
}

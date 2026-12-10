#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

#include "../Types.hpp"
#include "../Wrapper.hpp"

namespace hg {
	/** `<name>.tmp` then rename over the target; the old file survives any failure. */
	[[nodiscard]] extern bool writeAtomic(ref<const std::filesystem::path> path_, const std::span<const u8> bytes_) noexcept;
}

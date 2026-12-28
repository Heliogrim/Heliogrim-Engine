#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	struct ChangeNumber {
	public:
		[[nodiscard]] constexpr auto operator<=>(const ChangeNumber&) const noexcept = default;

	public:
		u64 value = 0uLL;
	};

	/** Component numbers are 32 bit and compared by age, so a wrap can add a visit but never lose one. */
	[[nodiscard]] bool isNewer(const u32 changed_, const ChangeNumber seen_, const ChangeNumber now_) noexcept;

	/** Number of a component that has not changed yet: `now_ + 2^31`. */
	[[nodiscard]] u32 unchangedAt(const ChangeNumber now_) noexcept;
}

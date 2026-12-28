#include "ChangeNumber.hpp"

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

bool engine::acs::isNewer(const u32 changed_, const ChangeNumber seen_, const ChangeNumber now_) noexcept {
	// Age of the change in 32 bit, age of the reader in 64 bit.
	return static_cast<u32>(now_.value) - changed_ < now_.value - seen_.value;
}

u32 engine::acs::unchangedAt(const ChangeNumber now_) noexcept {
	return static_cast<u32>(now_.value) + (1u << 31u);
}

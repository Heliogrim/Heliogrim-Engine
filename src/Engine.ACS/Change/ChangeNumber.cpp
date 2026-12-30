#include "ChangeNumber.hpp"

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

bool engine::acs::isNewer(const StoredNumber changed_, const ChangeNumber seen_, const ChangeNumber now_) noexcept {
	// Age of the reader in 64 bit, age of the change in the stored width.
	const auto behind = now_.value - seen_.value;
	return behind > changeWindow + 1uLL || static_cast<StoredNumber>(now_.value - changed_) < behind;
}

StoredNumber engine::acs::unchangedAt(const ChangeNumber now_) noexcept {
	return static_cast<StoredNumber>(now_.value - (changeWindow + 1uLL));
}

StoredNumber engine::acs::aged(
	const StoredNumber number_,
	const ChangeNumber written_,
	const ChangeNumber now_
) noexcept {
	const auto age = static_cast<StoredNumber>(written_.value - number_) + (now_.value - written_.value);
	return age > changeWindow + 1uLL ? unchangedAt(now_) : number_;
}

module;

module Engine.ACS;

import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

ChangeNumber ChangeClock::now() const noexcept {
	return ChangeNumber { _now.load(std::memory_order_relaxed) };
}

ChangeNumber ChangeClock::advance() noexcept {
	return ChangeNumber { _now.fetch_add(1uLL, std::memory_order_relaxed) };
}

void ChangeClock::debugStartAt(const ChangeNumber number_) noexcept {
	_now.store(number_.value, std::memory_order_relaxed);
}

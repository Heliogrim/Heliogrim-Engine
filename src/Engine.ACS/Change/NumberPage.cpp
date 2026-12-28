#include "NumberPage.hpp"

import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

// A plain store could lower the number: several writers raise it at once.
void NumberPage::raise(const ChangeNumber number_) noexcept {
	auto stored = std::atomic_ref { newest };
	auto current = stored.load(std::memory_order::relaxed);
	while (current < number_.value && not stored.compare_exchange_weak(current, number_.value, std::memory_order::relaxed)) {}
}

ref<NumberPage> NumberPage::of(ref<ChangeNumbers> numbers_) noexcept {
	const auto address = reinterpret_cast<std::uintptr_t>(&numbers_);
	return *reinterpret_cast<ptr<NumberPage>>(address & ~(sizeof(NumberPage) - 1uLL));
}

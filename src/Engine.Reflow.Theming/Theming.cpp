#include "Theming.hpp"

import std;

using namespace hg::engine::reflow::theming;
using namespace hg::engine::reflow;
using namespace hg;

/**/

Theming::Theming() noexcept = default;

Theming::~Theming() noexcept = default;

Opt<ref<const Theme>> Theming::getBaseTheme() const noexcept {
	constexpr static auto hashKey = hash::fnv1a("[Base]"sv);
	const auto it = _themes.find(hashKey);
	return it != _themes.end() ? Some(*it->second) : None;
}

Opt<ref<const Theme>> Theming::getTheme(StringView key_) const noexcept {
	const auto hashKey = hash::fnv1a(key_);
	const auto it = _themes.find(hashKey);
	return it != _themes.end() ? Some(*it->second) : None;
}

void Theming::storeBaseTheme(mref<Theme> theme_) {
	constexpr static auto hashKey = hash::fnv1a("[Base]"sv);
	const auto it = _themes.find(hashKey);

	if (it != _themes.end()) {
		*it->second = ::hg::move(theme_);
		return;
	}

	_themes.insert(std::make_pair(hashKey, make_uptr<Theme>(::hg::move(theme_))));
}

void Theming::storeTheme(StringView key_, mref<Theme> theme_) {
	const auto hashKey = hash::fnv1a(key_);
	const auto it = _themes.find(hashKey);

	if (it != _themes.end()) {
		*it->second = ::hg::move(theme_);
		return;
	}

	_themes.insert(std::make_pair(hashKey, make_uptr<Theme>(::hg::move(theme_))));
}

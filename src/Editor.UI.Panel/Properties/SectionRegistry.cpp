#include "SectionRegistry.hpp"

import Editor.UI;
import std;

using namespace hg::editor::ui;
using namespace hg;

void SectionRegistry::add(LiveSection section_) {

	std::erase_if(_sections, [](ref<const LiveSection> live_) { return live_.section.expired(); });
	_sections.emplace_back(::hg::move(section_));
}

void SectionRegistry::setAllCollapsed(const bool collapsed_) {
	for (const auto& live : _sections) {
		if (const auto section = live.section.lock(); section != nullptr) {
			section->setCollapsed(collapsed_);
			_folds.set(*live.key, collapsed_);
		}

		if (const auto advanced = live.advanced.lock(); advanced != nullptr) {
			advanced->setCollapsed(collapsed_);
			_folds.set(advancedKeyOf(*live.key), collapsed_);
		}
	}
}

ref<FoldStates> SectionRegistry::folds() noexcept {
	return _folds;
}

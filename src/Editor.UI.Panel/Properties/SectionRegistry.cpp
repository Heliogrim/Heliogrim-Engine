#include "SectionRegistry.hpp"

import Editor.UI;
import Editor.UI.Service;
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

u32 SectionRegistry::resetAll() {
	auto written = 0u;
	for (const auto& live : _sections) {
		if (not live.section.expired() && live.target != nullptr) {
			written += live.target->resetAll();
		}
	}
	return written;
}

bool SectionRegistry::hasTransform() const {
	return std::ranges::any_of(_sections, [](ref<const LiveSection> live_) {
		return not live_.section.expired() && service::isTransformSection(live_.key->property->section);
	});
}

ref<FoldStates> SectionRegistry::folds() noexcept {
	return _folds;
}
